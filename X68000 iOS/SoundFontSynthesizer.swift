//
//  SoundFontSynthesizer.swift
//  MPX68K for iOS
//
//  Plays the MIDI meant for the internal SC-55 or MT-32 with a SoundFont when the
//  module's ROMs are missing. The synthesis is in SoundFontEngine.cpp; this class only
//  schedules its audio, the same way as SC55Synthesizer and MT32Synthesizer.
//

import AVFoundation
import Foundation

final class SoundFontSynthesizer: InternalMIDISynthesizer {
    static let shared = SoundFontSynthesizer()
    private let worker = DispatchQueue(label: "MPX68K.SoundFont", qos: .userInteractive)
    private let output: InternalSynthOutput
    private let format = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 2)!
    private var engine: OpaquePointer? // X68SoundFont; non-nil while running
    private var pendingMIDI = SC55MIDIEventQueue(delivery: .completeMessages)
    private var bufferClock = InternalSynthBufferClock()
    private var clockGeneration = -1
    private let framesPerBuffer: AVAudioFrameCount = 384 // 8 ms, as the other modules
    private var audioBuffers: [AVAudioPCMBuffer] = []
    var onFailure: ((String) -> Void)? // Installed and called on the main queue.

    var outputLatency: TimeInterval { 2 * Double(framesPerBuffer) / format.sampleRate }

    var volume: Double {
        get {
            let saved = UserDefaults.standard.object(forKey: "SoundFontOutputVolume") as? NSNumber
            let value = saved?.doubleValue ?? 1.0
            return value.isFinite ? min(1.0, max(0.0, value)) : 1.0
        }
        set {
            guard newValue.isFinite else { return }
            let value = min(1.0, max(0.0, newValue))
            UserDefaults.standard.set(value, forKey: "SoundFontOutputVolume")
            worker.async { self.output.engine.mainMixerNode.outputVolume = Float(value) }
        }
    }

    private init() {
        output = InternalSynthOutput(format: format)
        output.engine.mainMixerNode.outputVolume = Float(volume)
        NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: output.engine, queue: nil) { [weak self] _ in
            self?.worker.async { self?.restartOutputOnWorker() }
        }
        NotificationCenter.default.addObserver(
            forName: AVAudioSession.interruptionNotification, object: nil, queue: nil) { [weak self] note in
            guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  AVAudioSession.InterruptionType(rawValue: raw) == .ended else { return }
            self?.worker.async { self?.restartOutputOnWorker() }
        }
    }

    static func failure(_ message: String) -> NSError {
        NSError(domain: "MPX68K.SoundFont", code: 1, userInfo: [NSLocalizedDescriptionKey: message])
    }

    func start(file: URL, as module: MIDIController.InternalSynth, completion: @escaping (Error?) -> Void) {
        worker.async {
            self.stopOnWorker()
            do {
                let mode = Int32(module == .mt32 ? X68SF_MODE_MT32 : X68SF_MODE_GS)
                guard let engine = X68SF_Open(file.path, mode, self.format.sampleRate) else {
                    throw Self.failure("\(file.lastPathComponent) を SoundFont として読み込めませんでした。")
                }
                self.engine = engine
                while self.audioBuffers.count < 3 {
                    guard let buffer = AVAudioPCMBuffer(pcmFormat: self.format, frameCapacity: self.framesPerBuffer) else {
                        throw Self.failure("SoundFont の音声バッファを確保できませんでした。")
                    }
                    self.audioBuffers.append(buffer)
                }
                try self.output.play(self.audioBuffers, schedule: self.scheduleBuffer)
                DispatchQueue.main.async { completion(nil) }
            } catch {
                self.stopOnWorker()
                DispatchQueue.main.async { completion(error) }
            }
        }
    }

    func stop() { worker.async { self.stopOnWorker() } }

    private func stopOnWorker() {
        output.stop()
        pendingMIDI = SC55MIDIEventQueue(delivery: .completeMessages)
        if let engine { X68SF_Close(engine) }
        engine = nil
    }

    func reset() {
        worker.async {
            guard let engine = self.engine else { return }
            self.output.discardBuffers()
            self.pendingMIDI = SC55MIDIEventQueue(delivery: .completeMessages)
            X68SF_Reset(engine)
            self.resumeOutputOnWorker()
        }
    }

    func setPaused(_ paused: Bool) {
        worker.async {
            self.output.setPaused(paused, running: self.engine != nil, resume: self.resumeOutputOnWorker)
        }
    }

    func send(_ event: [UInt8], delayMs: Double = 0) {
        guard delayMs.isFinite else { return }
        let deadline = ProcessInfo.processInfo.systemUptime + max(0, delayMs) / 1000
        worker.async {
            guard self.engine != nil else { return }
            guard self.pendingMIDI.enqueue(event, deadline: deadline) else {
                self.fail("SoundFont 音源の MIDI 入力が処理上限を超えました。音源を再選択してください。")
                return
            }
        }
    }

    private func restartOutputOnWorker() {
        guard engine != nil else { return }
        output.discardBuffers()
        guard !output.isPaused else { return }
        resumeOutputOnWorker()
    }

    private func resumeOutputOnWorker() {
        do {
            try output.play(audioBuffers, schedule: scheduleBuffer)
        } catch {
            fail("SoundFont 音源の音声出力を再開できませんでした: \(error.localizedDescription)")
        }
    }

    private func fail(_ message: String) {
        stopOnWorker()
        DispatchQueue.main.async { self.onFailure?(message) }
    }

    private func scheduleBuffer(_ buffer: AVAudioPCMBuffer, generation: Int) {
        guard let engine, output.generation == generation,
              let channels = buffer.floatChannelData else { return }
        if clockGeneration != generation {
            clockGeneration = generation
            bufferClock.reset()
        }
        let frames = Int(framesPerBuffer)
        let start = bufferClock.bufferStart(now: ProcessInfo.processInfo.systemUptime,
                                            period: Double(frames) / format.sampleRate)
        _ = pendingMIDI.render(bufferStart: start, frames: frames, sampleRate: format.sampleRate, send: { chunk in
            X68SF_Send(engine, chunk.baseAddress, chunk.count)
            return true
        }, render: { offset, count in
            X68SF_Render(engine, channels[0] + offset, channels[1] + offset, count)
            return true
        })
        buffer.frameLength = framesPerBuffer
        output.player.scheduleBuffer(buffer, completionCallbackType: .dataConsumed) { [weak self] _ in
            guard let self else { return }
            self.worker.async { self.scheduleBuffer(buffer, generation: generation) }
        }
    }
}
