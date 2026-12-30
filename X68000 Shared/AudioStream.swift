#if false

//import Foundation
import AVFoundation


class AudioStream {
    

    var samplingrate = 22050

    init (samplingrate: Int) {
		self.samplingrate = samplingrate
    }


    
    // エンジンの生成
    let audioEngine = AVAudioEngine()
    // ソースノードの生成
    let player = AVAudioPlayerNode()
    
    var buffer :AVAudioPCMBuffer?
    
    

    
    private var sourceNode : AVAudioSourceNode?
	func play(  )
    {
        debugLog("Audio Play", category: .audio)

        // プレイヤーノードからオーディオフォーマットを取得
             let outputNode = audioEngine.outputNode
        let format = outputNode.inputFormat(forBus: 0)
        debugLog("Audio sample rate: \(format.sampleRate)", category: .audio)
        debugLog("Audio format: \(format.commonFormat)", category: .audio)
		let audioFormat :AVAudioFormat = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: Double(self.samplingrate), channels: 2, interleaved: true )!// player.outputFormat(forBus: 0)
        let sampleRate = Float(audioFormat.sampleRate)
        debugLog("sampleRate: \(sampleRate)", category: .audio)
            
        
        sourceNode = AVAudioSourceNode(format: audioFormat , renderBlock: { (_, timeStamp, frameCount, audioBufferList) -> OSStatus in

                let ablPointer = UnsafeMutableAudioBufferListPointer(audioBufferList)
                let buf: UnsafeMutableBufferPointer<Int16> = UnsafeMutableBufferPointer(ablPointer[0])
                        debugLog("mNumberBuffers: \(audioBufferList.pointee.mNumberBuffers)", category: .audio)
                        debugLog("mDataByteSize: \(audioBufferList.pointee.mBuffers.mDataByteSize)", category: .audio)
                        debugLog("mNumberChannels: \(audioBufferList.pointee.mBuffers.mNumberChannels)", category: .audio)
        debugLog("frameCount: \(frameCount)", category: .audio)
                X68000_AudioCallBack(ablPointer[0].mData, UInt32(frameCount));

            return noErr
        })

        // オーディオエンジンにプレイヤーをアタッチ
        sourceNode?.reset()
        audioEngine.attach(sourceNode!)

        let mixer = audioEngine.mainMixerNode

        audioEngine.connect(sourceNode!, to: mixer, format: audioFormat)
        //        audioEngine.attach(player)
        // プレイヤーノードとミキサーノードを接続
  //      audioEngine.connect(player, to: mixer, format: audioFormat)
        // 再生の開始を設定
//        alloc()
        audioEngine.prepare()
        do {
          // エンジンを開始
          try audioEngine.start()
          // 再生
//          player.play()
        } catch let error {
          errorLog("Audio error", error: error, category: .audio)
        }



    }
    func stop()
    {
        debugLog("Audio Stop", category: .audio)

    }
    func pause()
    {
        debugLog("Audio Pause", category: .audio)

    }
    func close()
    {
        debugLog("Audio Close", category: .audio)
    }
}


 #else

import Foundation
import AudioToolbox
#if os(iOS)
import AVFoundation
#endif

func bridge<T : AnyObject>(_ obj : T) -> UnsafeRawPointer {
    return UnsafeRawPointer(Unmanaged.passUnretained(obj).toOpaque())
}

func bridge<T : AnyObject>(_ ptr : UnsafeRawPointer) -> T {
    return Unmanaged<T>.fromOpaque(ptr).takeUnretainedValue()
}

#if os(iOS)

private func remoteIORenderCallback(
    inRefCon: UnsafeMutableRawPointer,
    ioActionFlags: UnsafeMutablePointer<AudioUnitRenderActionFlags>,
    inTimeStamp: UnsafePointer<AudioTimeStamp>,
    inBusNumber: UInt32,
    inNumberFrames: UInt32,
    ioData: UnsafeMutablePointer<AudioBufferList>?
) -> OSStatus {
    guard let ioData = ioData else { return noErr }
    let abl = UnsafeMutableAudioBufferListPointer(ioData)
    guard let first = abl.first, let mData = first.mData, inNumberFrames > 0 else {
        return noErr
    }

    let capacityFrames = first.mDataByteSize / 4  // 16-bit stereo frames
    let frames = min(inNumberFrames, capacityFrames)
    let stream: AudioStream = bridge(inRefCon)

    if frames > 0 && frames <= 8192 {
        let mAudioDataPtr = UnsafeMutablePointer<Int16>(OpaquePointer(mData))
        X68000_AudioCallBack(mAudioDataPtr, frames)
        stream.tapRenderedAudio(mData, frameCount: Int(frames))
    } else {
        memset(mData, 0, Int(first.mDataByteSize))
    }
    return noErr
}

/// Low-latency iOS audio output backed directly by RemoteIO AudioUnit so the
/// 5 ms AVAudioSession I/O buffer (AppDelegate) is not hidden behind multi-buffer
/// AudioQueue latency.
class AudioStream {
    static var recordingTap: ((UnsafeRawPointer, Int, Int) -> Void)?

    var dataFormat: AudioStreamBasicDescription
    private var audioUnit: AudioComponentInstance? = nil
    private let stateLock = NSLock()
    private var isRunning: Bool = false
    /// play() was asked for and not taken back, whatever the system did to the unit (main thread).
    private var wantsPlayback = false
    private var observers: [NSObjectProtocol] = []

    /// Posted on the main thread once the audio session is set up again after the media
    /// services were reset, which leaves every audio unit dead.
    static let sessionWasRebuilt = Notification.Name("MPX68K.audioSessionWasRebuilt")

    var samplingrate = 22050

    init(samplingrate: Int) {
        self.samplingrate = samplingrate

        dataFormat = AudioStreamBasicDescription(
            mSampleRate:        Float64(samplingrate),
            mFormatID:          kAudioFormatLinearPCM,
            mFormatFlags:       kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
            mBytesPerPacket:    4,
            mFramesPerPacket:   1,
            mBytesPerFrame:     4,
            mChannelsPerFrame:  2,
            mBitsPerChannel:    16,
            mReserved:          0
        )

        setupAudioUnit()

        // An interruption (a call, Siri, an alarm) stops the unit. It can end without the app
        // becoming active again, or only after that, so play() from there is not enough.
        observers.append(NotificationCenter.default.addObserver(
            forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
            guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  AVAudioSession.InterruptionType(rawValue: raw) == .ended,
                  let self, self.wantsPlayback else { return }
            self.stopUnit()
            self.play()
        })
        observers.append(NotificationCenter.default.addObserver(
            forName: Self.sessionWasRebuilt, object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            self.disposeUnit()
            self.setupAudioUnit()
            if self.wantsPlayback { self.play() }
        })
    }

    deinit {
        close()
    }

    private func setupAudioUnit() {
        var desc = AudioComponentDescription(
            componentType: kAudioUnitType_Output,
            componentSubType: kAudioUnitSubType_RemoteIO,
            componentManufacturer: kAudioUnitManufacturer_Apple,
            componentFlags: 0,
            componentFlagsMask: 0
        )

        guard let component = AudioComponentFindNext(nil, &desc) else {
            errorLog("RemoteIO AudioComponent not found", category: .audio)
            return
        }

        var unit: AudioComponentInstance?
        let newStatus = AudioComponentInstanceNew(component, &unit)
        guard newStatus == noErr, let unit else {
            errorLog("Failed to create RemoteIO AudioUnit: \(newStatus)", category: .audio)
            return
        }

        // Enable output on bus 0 (playback)
        var enableOutput: UInt32 = 1
        var status = AudioUnitSetProperty(
            unit,
            kAudioOutputUnitProperty_EnableIO,
            kAudioUnitScope_Output,
            0,
            &enableOutput,
            UInt32(MemoryLayout<UInt32>.size)
        )
        guard status == noErr else {
            errorLog("Failed to enable RemoteIO output: \(status)", category: .audio)
            AudioComponentInstanceDispose(unit)
            return
        }

        // Set PCM input format on output bus 0; RemoteIO converts to hardware rate/format.
        var streamFormat = dataFormat
        status = AudioUnitSetProperty(
            unit,
            kAudioUnitProperty_StreamFormat,
            kAudioUnitScope_Input,
            0,
            &streamFormat,
            UInt32(MemoryLayout<AudioStreamBasicDescription>.size)
        )
        guard status == noErr else {
            errorLog("Failed to set RemoteIO stream format: \(status)", category: .audio)
            AudioComponentInstanceDispose(unit)
            return
        }

        // Allow up to 4096 frames per slice so background playback survives screen lock.
        var maxFrames: UInt32 = 4096
        status = AudioUnitSetProperty(
            unit,
            kAudioUnitProperty_MaximumFramesPerSlice,
            kAudioUnitScope_Global,
            0,
            &maxFrames,
            UInt32(MemoryLayout<UInt32>.size)
        )
        if status != noErr {
            errorLog("Failed to set RemoteIO max frames per slice: \(status)", category: .audio)
        }

        var callbackStruct = AURenderCallbackStruct(
            inputProc: remoteIORenderCallback,
            inputProcRefCon: UnsafeMutableRawPointer(mutating: bridge(self))
        )
        status = AudioUnitSetProperty(
            unit,
            kAudioUnitProperty_SetRenderCallback,
            kAudioUnitScope_Input,
            0,
            &callbackStruct,
            UInt32(MemoryLayout<AURenderCallbackStruct>.size)
        )
        guard status == noErr else {
            errorLog("Failed to set RemoteIO render callback: \(status)", category: .audio)
            AudioComponentInstanceDispose(unit)
            return
        }

        status = AudioUnitInitialize(unit)
        if status != noErr {
            errorLog("Failed to initialize RemoteIO AudioUnit: \(status)", category: .audio)
            AudioComponentInstanceDispose(unit)
            return
        }

        self.audioUnit = unit
        debugLog("RemoteIO AudioUnit initialized at \(samplingrate) Hz", category: .audio)
    }

    /// OPM/ADPCM software backlog for internal MIDI synchronization. RemoteIO and
    /// the synth's AVAudioEngine share the device I/O buffer and output latency.
    /// nil while the unit is not running. Callable from any thread.
    func pendingOutputSeconds() -> TimeInterval? {
        stateLock.lock()
        let running = isRunning
        stateLock.unlock()
        guard running, samplingrate > 0 else { return nil }
        let backlog = max(0, Int64(X68000_GetAudioBacklogFrames()))
        return Double(backlog) / Double(samplingrate)
    }

    func tapRenderedAudio(_ audioData: UnsafeMutableRawPointer?, frameCount: Int) {
        guard frameCount > 0,
              let audioData = audioData,
              let recordingTap = AudioStream.recordingTap else {
            return
        }

        recordingTap(UnsafeRawPointer(audioData), frameCount, samplingrate)
    }

    func play() {
        debugLog("Audio Play", category: .audio)
        wantsPlayback = true
        guard let unit = audioUnit else { return }
        let result = AudioOutputUnitStart(unit)
        if result != noErr {
            errorLog("Failed to start RemoteIO AudioUnit: \(result)", category: .audio)
        } else {
            stateLock.lock()
            isRunning = true
            stateLock.unlock()
        }
    }

    func stop() {
        debugLog("Audio Stop", category: .audio)
        wantsPlayback = false
        stopUnit()
    }

    private func stopUnit() {
        guard let unit = audioUnit else { return }
        let result = AudioOutputUnitStop(unit)
        if result != noErr {
            errorLog("Failed to stop RemoteIO AudioUnit: \(result)", category: .audio)
        }
        stateLock.lock()
        isRunning = false
        stateLock.unlock()
    }

    func pause() {
        debugLog("Audio Pause", category: .audio)
        stop()
    }

    func close() {
        debugLog("Audio Close", category: .audio)
        wantsPlayback = false
        observers.forEach(NotificationCenter.default.removeObserver)
        observers.removeAll()
        disposeUnit()
    }

    private func disposeUnit() {
        guard let unit = audioUnit else { return }
        AudioOutputUnitStop(unit)
        AudioUnitUninitialize(unit)
        AudioComponentInstanceDispose(unit)
        audioUnit = nil
        stateLock.lock()
        isRunning = false
        stateLock.unlock()
    }
}

#else

func outputCallback(_ data: UnsafeMutableRawPointer?, queue: AudioQueueRef, buffer: AudioQueueBufferRef) {
    
    let audioData = buffer.pointee.mAudioData
    let size = buffer.pointee.mAudioDataBytesCapacity / 4  // Size in 16-bit stereo frames
    let stream: AudioStream? = data.map { bridge($0) }
    
    // Safety check for reasonable buffer size
    if size > 0 && size <= 8192 {
        let mAudioDataPtr = UnsafeMutablePointer<Int16>(OpaquePointer(audioData))
        
        // Let the X68000 audio core fill the buffer directly
        X68000_AudioCallBack(mAudioDataPtr, UInt32(size))
        stream?.tapRenderedAudio(audioData, frameCount: Int(size))
        
        buffer.pointee.mAudioDataByteSize = buffer.pointee.mAudioDataBytesCapacity
        AudioQueueEnqueueBuffer(queue, buffer, 0, nil)
        stream?.noteEnqueued(frames: Int64(size))
    } else {
        // Fallback: clear and enqueue if size is invalid
        memset(audioData, 0, Int(buffer.pointee.mAudioDataBytesCapacity))
        stream?.tapRenderedAudio(audioData, frameCount: Int(size))
        buffer.pointee.mAudioDataByteSize = buffer.pointee.mAudioDataBytesCapacity
        AudioQueueEnqueueBuffer(queue, buffer, 0, nil)
        stream?.noteEnqueued(frames: Int64(size))
    }
}


class AudioStream {
    static var recordingTap: ((UnsafeRawPointer, Int, Int) -> Void)?

    var dataFormat:     AudioStreamBasicDescription
    var queue:          AudioQueueRef? = nil

    var buffers =       [AudioQueueBufferRef?](repeating: nil, count: 4)

    var bufferByteSize: UInt32
    private var framesPerBuffer: UInt32 = 0
    // Frames handed to the queue since it was created; compared with the queue's
    // timeline to know how much audio is still waiting to be played.
    private let latencyLock = NSLock()
    private var enqueuedFrames: Int64 = 0
    
	var samplingrate = 22050
	
	init (samplingrate: Int) {
		self.samplingrate = samplingrate

        dataFormat = AudioStreamBasicDescription(
            mSampleRate:        Float64(samplingrate),
            mFormatID:          kAudioFormatLinearPCM,
            mFormatFlags:       kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
            mBytesPerPacket:    4,
            mFramesPerPacket:   1,
            mBytesPerFrame:     4,
            mChannelsPerFrame:  2,
            mBitsPerChannel:    16,
            mReserved:          0
        )

        let bufferDurationSeconds: Float64 = 0.1
        let framesPerBuffer = UInt32(Float64(samplingrate) * bufferDurationSeconds)
        self.framesPerBuffer = framesPerBuffer
        bufferByteSize = framesPerBuffer * dataFormat.mBytesPerFrame
        
        debugLog("Audio buffer: \(framesPerBuffer) frames, \(bufferByteSize) bytes", category: .audio)
//return;
        AudioQueueNewOutput(
            &dataFormat,
            outputCallback,
            unsafeBitCast(self, to: UnsafeMutableRawPointer.self),
            nil,  // Use internal thread for better performance
            nil,  // Use internal thread for better performance
            0,
            &queue)
        
        // Set audio queue properties for better performance and stability
        if let queue = queue {
            // Disable level metering for better performance
            var enableLevelMetering: UInt32 = 0
            AudioQueueSetProperty(queue, kAudioQueueProperty_EnableLevelMetering, &enableLevelMetering, UInt32(MemoryLayout<UInt32>.size))
        }
        
        load()
    
    }

    func noteEnqueued(frames: Int64) {
        latencyLock.lock()
        enqueuedFrames += frames
        latencyLock.unlock()
    }

    /// Seconds until OPM/ADPCM audio the emulation generates now is played: the core's
    /// ring-buffer backlog plus what the AudioQueue holds but has not played yet.
    /// nil while the queue is not running. Callable from any thread.
    func pendingOutputSeconds() -> TimeInterval? {
        guard let queue, samplingrate > 0 else { return nil }
        var timeStamp = AudioTimeStamp()
        var discontinuity: DarwinBoolean = false
        guard AudioQueueGetCurrentTime(queue, nil, &timeStamp, &discontinuity) == noErr,
              timeStamp.mFlags.contains(.sampleTimeValid), timeStamp.mSampleTime.isFinite else { return nil }
        let played = Int64(timeStamp.mSampleTime)
        let capacity = Int64(buffers.count) * Int64(framesPerBuffer)
        latencyLock.lock()
        var queued = enqueuedFrames - played
        // The timeline restarts after a stop; re-anchor instead of reporting nonsense.
        if queued > capacity {
            enqueuedFrames = played + capacity
            queued = capacity
        } else if queued < 0 {
            enqueuedFrames = played
            queued = 0
        }
        latencyLock.unlock()
        let backlog = max(0, Int64(X68000_GetAudioBacklogFrames()))
        return Double(queued + backlog) / Double(samplingrate)
    }

    func tapRenderedAudio(_ audioData: UnsafeMutableRawPointer?, frameCount: Int) {
        guard frameCount > 0,
              let audioData = audioData,
              let recordingTap = AudioStream.recordingTap else {
            return
        }

        recordingTap(UnsafeRawPointer(audioData), frameCount, samplingrate)
    }

    func load()
    {
        if let queue = self.queue {
            
            // Allocate and pre-fill all buffers
            for i in 0..<buffers.count {
                AudioQueueAllocateBuffer(queue, bufferByteSize, &buffers[i])
                if let buffer = buffers[i] {
                    // Pre-fill buffer with silence to ensure smooth startup
                    memset(buffer.pointee.mAudioData, 0, Int(bufferByteSize))
                    buffer.pointee.mAudioDataByteSize = bufferByteSize
                    outputCallback(unsafeBitCast(self, to: UnsafeMutableRawPointer.self), queue: queue, buffer: buffer)
                }
            }
            
            // Flush any previous state and prime the queue
            AudioQueueFlush(queue)
            let primeResult = AudioQueuePrime(queue, 0, nil)
            if primeResult != noErr {
                errorLog("Failed to prime audio queue: \(primeResult)", category: .audio)
            }
        }
    }

    func play()
    {
        debugLog("Audio Play", category: .audio)
        // Always start: harmless on a running queue, and the only way back after the
        // system stopped it (a call, Siri) without telling us when.
        if let queue = self.queue {
            let result = AudioQueueStart(queue, nil)
            if result != noErr {
                errorLog("Failed to start audio queue: \(result)", category: .audio)
            }
        }
    }
    
    func stop()
    {
        debugLog("Audio Stop", category: .audio)
        if let queue = self.queue {
            let result = AudioQueueStop(queue, true)  // immediate stop
            if result != noErr {
                errorLog("Failed to stop audio queue: \(result)", category: .audio)
            }
        }
    }

    func pause()
    {
        debugLog("Audio Pause", category: .audio)
        if let queue = self.queue {
            let result = AudioQueuePause(queue)
            if result != noErr {
                errorLog("Failed to pause audio queue: \(result)", category: .audio)
            }
        }
    }
    func close()
    {
        debugLog("Audio Close", category: .audio)

        if let queue = self.queue {
            // Stop audio queue first
            AudioQueueStop(queue, true)
            
            // Flush any remaining buffers
            AudioQueueFlush(queue)
            
            // Free all buffers
            for buffer in buffers {
                if let buffer = buffer {
                    AudioQueueFreeBuffer(queue, buffer)
                }
            }
            
            // Dispose of the queue
            let result = AudioQueueDispose(queue, true)
            if result != noErr {
                errorLog("Failed to dispose audio queue: \(result)", category: .audio)
            }
            
            self.queue = nil
        }
    }
}

#endif

#endif
