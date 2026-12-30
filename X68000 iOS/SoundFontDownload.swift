//
//  SoundFontDownload.swift
//  MPX68K for iOS
//
//  Finds the SoundFont that replaces missing SC-55 / MT-32 ROMs, and fetches
//  MuseScore_General (MIT licence, see LICENSES/THIRD_PARTY_NOTICES.txt) when the user
//  asks for it. The file is about 216 MB, so it is not shipped with the app.
//

import CryptoKit
import Foundation

enum SoundFontLibrary {
    static let filename = "MuseScore_General.sf2"

    /// The SoundFont to use in Documents/MPX68K: one the user put there, else the
    /// downloaded one. Files that aren't usable SoundFont 2 files are skipped.
    static func installed(in folder: URL? = MIDIController.romLibraryFolder) -> URL? {
        guard let folder, let files = try? FileManager.default.contentsOfDirectory(
            at: folder, includingPropertiesForKeys: nil, options: .skipsHiddenFiles) else { return nil }
        return files.filter { $0.pathExtension.lowercased() == "sf2" }
            .sorted { a, b in
                let (x, y) = (a.lastPathComponent, b.lastPathComponent)
                return (x == filename) == (y == filename) ? x < y : y == filename
            }
            .first { X68SF_IsUsable($0.path) }
    }
}

/// One background download, so it goes on while the app is suspended. Main thread only,
/// except for the delegate methods.
final class SoundFontDownload: NSObject, URLSessionDownloadDelegate {
    static let shared = SoundFontDownload()

    static let source = URL(string: "https://ftp.osuosl.org/pub/musescore/soundfont/MuseScore_General/MuseScore_General.sf2")!
    static let size: Int64 = 215_614_036
    static let sha256 = "ee51d2c4b1525e70f19a45909c4fd7a2e26d91d115fa89dbf5a6bc413d8b9bf3"
    static let sessionIdentifier = "MPX68K.SoundFont"

    enum Failure: LocalizedError {
        case http(Int), mismatch, noSpace, cannotSave(String)

        var errorDescription: String? {
            switch self {
            case .http(let status): return "サーバーがエラーを返しました（HTTP \(status)）。"
            case .mismatch: return "取得したファイルが想定の内容と一致しないため使いません。配布ファイルが変わった可能性があります。"
            case .noSpace: return "空き容量が足りません。約 500 MB 空けてからやり直してください。"
            case .cannotSave(let message): return "MPX68K フォルダに保存できませんでした（\(message)）。"
            }
        }
    }

    /// 0...1 while downloading, nil otherwise.
    private(set) var progress: Double?
    /// Called once per download on the main queue. Not called when the user cancels.
    /// Success tells whether the MIDI output changed to the choice waiting for the download.
    var onFinish: ((Result<Bool, Error>) -> Void)?
    /// From the app delegate when the system relaunches the app for this session.
    var backgroundCompletion: (() -> Void)?

    private var task: URLSessionDownloadTask?
    /// Downloads the user cancelled. Their file may already be on its way to be installed.
    /// Also read on the session's queue, hence the lock.
    private var cancelledTasks: Set<Int> = []
    private let cancelledLock = NSLock()
    private func isCancelled(_ task: URLSessionTask) -> Bool {
        cancelledLock.lock()
        defer { cancelledLock.unlock() }
        return cancelledTasks.contains(task.taskIdentifier)
    }
    private lazy var session: URLSession = {
        let configuration = URLSessionConfiguration.background(withIdentifier: Self.sessionIdentifier)
        configuration.isDiscretionary = false
        configuration.sessionSendsLaunchEvents = true
        return URLSession(configuration: configuration, delegate: self, delegateQueue: nil)
    }()
    private static var resumeFile: URL? {
        FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask).first?
            .appendingPathComponent("MuseScore_General.resume")
    }

    /// Picks up a download that was running when the app was last closed.
    func reconnect() {
        session.getAllTasks { tasks in
            DispatchQueue.main.async {
                guard self.task == nil,
                      let task = tasks.first(where: { $0.state == .running }) as? URLSessionDownloadTask else { return }
                self.task = task
                self.progress = Self.fraction(task.countOfBytesReceived)
            }
        }
    }

    func start() throws {
        guard task == nil else { return }
        let home = URL(fileURLWithPath: NSHomeDirectory())
        if let free = try? home.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
            .volumeAvailableCapacityForImportantUsage, free < Self.size * 2 {
            throw Failure.noSpace
        }
        let task: URLSessionDownloadTask
        if let file = Self.resumeFile, let data = try? Data(contentsOf: file) {
            try? FileManager.default.removeItem(at: file)
            task = session.downloadTask(withResumeData: data)
        } else {
            var request = URLRequest(url: Self.source)
            request.setValue("MPX68K", forHTTPHeaderField: "User-Agent")
            task = session.downloadTask(with: request)
        }
        self.task = task
        progress = 0
        task.resume()
    }

    /// Stops the download; starting again continues where it left off.
    func cancel() {
        let cancelled = task
        task = nil
        progress = nil
        guard let cancelled else { return }
        cancelledLock.lock()
        cancelledTasks.insert(cancelled.taskIdentifier)
        cancelledLock.unlock()
        cancelled.cancel { data in Self.saveResumeData(data) }
    }

    private static func saveResumeData(_ data: Data?) {
        guard let file = resumeFile, let data else { return }
        try? data.write(to: file, options: .atomic)
    }

    private static func fraction(_ bytes: Int64) -> Double { min(1, max(0, Double(bytes) / Double(size))) }

    private func finish(_ finished: URLSessionTask, _ result: Result<URL, Error>) {
        DispatchQueue.main.async {
            // After a relaunch the result can arrive before reconnect() has found the task.
            guard !self.isCancelled(finished),
                  self.task == nil || self.task?.taskIdentifier == finished.taskIdentifier else { return }
            self.task = nil
            self.progress = nil
            let outcome = result.map { _ in MIDIController.applyPendingSoundFontChoice() }
            self.onFinish?(outcome)
        }
    }

    // MARK: URLSessionDownloadDelegate (session's queue)

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        DispatchQueue.main.async {
            guard self.task?.taskIdentifier == downloadTask.taskIdentifier else { return }
            self.progress = Self.fraction(totalBytesWritten)
        }
    }

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
        // `location` is deleted when this returns.
        let result = Result { () throws -> URL in
            if let http = downloadTask.response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
                throw Failure.http(http.statusCode)
            }
            guard let folder = MIDIController.romLibraryFolder else { throw Failure.cannotSave("Documents") }
            return try Self.install(location, in: folder) { self.isCancelled(downloadTask) }
        }
        finish(downloadTask, result)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        guard let error = error as NSError? else { return } // reported above
        Self.saveResumeData(error.userInfo[NSURLSessionDownloadTaskResumeData] as? Data)
        if error.domain == NSURLErrorDomain, error.code == NSURLErrorCancelled { return }
        finish(task, .failure(error))
    }

    func urlSessionDidFinishEvents(forBackgroundURLSession session: URLSession) {
        DispatchQueue.main.async {
            self.backgroundCompletion?()
            self.backgroundCompletion = nil
        }
    }

    // MARK: Installing

    /// Checks the downloaded file and moves it into the library folder.
    static func install(_ file: URL, in folder: URL, sha256 expected: String = sha256,
                        isCancelled: () -> Bool = { false }) throws -> URL {
        guard try digest(of: file) == expected else { throw Failure.mismatch }
        if isCancelled() { throw CancellationError() } // finish() drops the result
        let files = FileManager.default
        var destination = folder.appendingPathComponent(SoundFontLibrary.filename)
        do {
            try files.createDirectory(at: folder, withIntermediateDirectories: true)
            if files.fileExists(atPath: destination.path) {
                // Only an unusable file gets here (otherwise nothing had to be downloaded)
                // or the same one.
                _ = try files.replaceItemAt(destination, withItemAt: file)
            } else {
                try files.moveItem(at: file, to: destination)
            }
            // It can be downloaded again, so keep it out of the user's backups.
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            try? destination.setResourceValues(values)
        } catch {
            throw Failure.cannotSave(error.localizedDescription)
        }
        return destination
    }

    static func digest(of file: URL) throws -> String {
        let handle = try FileHandle(forReadingFrom: file)
        defer { try? handle.close() }
        var hash = SHA256()
        while try autoreleasepool(invoking: {
            guard let data = try handle.read(upToCount: 1 << 20), !data.isEmpty else { return false }
            hash.update(data: data)
            return true
        }) {}
        return hash.finalize().map { String(format: "%02x", $0) }.joined()
    }
}
