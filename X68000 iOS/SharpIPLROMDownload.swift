//
//  SharpIPLROMDownload.swift
//  MPX68K for iOS
//
//  Fetches the IPL-ROM that Sharp released free of charge (X68000 EXPERT,
//  version 1.0) from X68000 LIBRARY, for users who have no IPLROM.DAT.
//
//  The ROM is not shipped with the app. Its licence (許諾条件.txt, in the
//  archive) lets users run it on X-series machines and their emulators and
//  forbids any commercial distribution, so the user downloads it to their own
//  device and agrees to that licence before it is saved.
//
//  The site serves the archive over plain HTTP only (its HTTPS certificate is
//  self-signed), so the ROM and licence are checked against fixed SHA-256 digests and
//  used only when both match. retropc.net is the one HTTP exception in
//  Info.plist (NSAppTransportSecurity).
//

import CryptoKit
import Darwin
import Foundation

enum SharpIPLROMDownload {
    static let archiveURL = URL(string: "http://retropc.net/x68000/software/sharp/x68bios/X68BIOSE.LZH")!
    static let archiveName = "X68BIOSE.LZH"
    /// IPLROM.DAT in X68BIOSE.LZH: IPL-ROM 1.0, 131,072 bytes.
    static let iplROMSHA256 = "8ead1d0f4ebb9c59a7fa118596f819e191c310442a00c56ab5ec5e9e7a189677"
    private static let termsSHA256 = "6d8e254081388c32d748757327313aa831efd7fc785b24678d770be9efbaf00f"
    /// Where the licence is saved next to the ROM, as the licence asks it to
    /// accompany copies.
    static let termsFilename = "IPLROM_許諾条件.txt"

    /// The archive is about 67 KB; anything much larger is not it.
    private static let maxArchiveSize = 1 << 20

    struct Package {
        let iplROM: Data
        let terms: String
    }

    enum Failure: LocalizedError {
        case network(String)
        case http(Int)
        case tooLarge
        case archive(String)
        case missingROM
        case invalidTerms
        case checksumMismatch
        case alreadyInstalled
        case conflictingTerms
        case cannotSave

        var errorDescription: String? {
            switch self {
            case .network(let message): return "ダウンロードできませんでした（\(message)）。"
            case .http(let status): return "サーバーがエラーを返しました（HTTP \(status)）。"
            case .tooLarge: return "ダウンロードしたファイルが想定より大きいため使いません。"
            case .archive(let message): return "アーカイブを展開できませんでした（\(message)）。"
            case .missingROM: return "アーカイブに IPLROM.DAT が入っていません。"
            case .invalidTerms:
                return "許諾条件を確認できないため、IPL-ROM は保存しません。"
            case .checksumMismatch:
                return "取得した IPLROM.DAT が想定の内容と一致しないため使いません。配布ファイルが変わったか、通信途中で書き換えられた可能性があります。"
            case .alreadyInstalled:
                return "MPX68K フォルダに IPLROM.DAT が既にあります。移動または削除してからやり直してください。"
            case .conflictingTerms:
                return "既存の許諾条件ファイルが配布版と異なるため、上書きせずに中止しました。"
            case .cannotSave: return "MPX68K フォルダに保存できませんでした。"
            }
        }
    }

    static func download(session: URLSession = .shared) async throws -> Package {
        var request = URLRequest(url: archiveURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
        request.setValue("MPX68K", forHTTPHeaderField: "User-Agent")
        var data = Data()
        do {
            let (bytes, response) = try await session.bytes(for: request)
            defer { bytes.task.cancel() }
            if let http = response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
                throw Failure.http(http.statusCode)
            }
            guard response.expectedContentLength <= Int64(maxArchiveSize) else { throw Failure.tooLarge }
            for try await byte in bytes {
                guard data.count < maxArchiveSize else { throw Failure.tooLarge }
                data.append(byte)
            }
        } catch let failure as Failure {
            throw failure
        } catch {
            throw Failure.network(error.localizedDescription)
        }
        return try extract(data)
    }

    /// Unpacks the archive and checks the ROM. Separate from the download so
    /// it can be tested against a local copy.
    static func extract(_ archiveData: Data) throws -> Package {
        guard archiveData.count <= maxArchiveSize else { throw Failure.tooLarge }
        let archive: LZHArchive
        do {
            archive = try LZHArchive(archiveData, maxEntrySize: maxArchiveSize, maxTotalSize: maxArchiveSize)
        } catch {
            throw Failure.archive(error.localizedDescription)
        }
        guard let rom = archive.entry(named: "IPLROM.DAT")?.data else { throw Failure.missingROM }
        let digest = SHA256.hash(data: rom).map { String(format: "%02x", $0) }.joined()
        guard digest == iplROMSHA256 else { throw Failure.checksumMismatch }

        // Verify the original Shift-JIS bytes before presenting the agreement.
        guard let rawTerms = archive.entry(named: "許諾条件.txt")?.data,
              SHA256.hash(data: rawTerms).map({ String(format: "%02x", $0) }).joined() == termsSHA256,
              let terms = String(data: rawTerms, encoding: .shiftJIS) else {
            throw Failure.invalidTerms
        }
        return Package(iplROM: rom, terms: terms)
    }
}

/// Publish complete files without replacing anything already in Documents.
enum IPLROMStorage {
    private static let files = FileManager.default

    private static func stage(beside destination: URL, perform: (URL) throws -> Void) throws {
        // Serialize publication and rollback across app instances. Never block the UI.
        let parent = destination.deletingLastPathComponent()
        let fd = open(parent.path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)
        guard fd >= 0 else { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
        defer { close(fd) }
        guard flock(fd, LOCK_EX | LOCK_NB) == 0 else {
            throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO)
        }
        let directory = parent
            .appendingPathComponent(".rom-" + UUID().uuidString, isDirectory: true)
        try files.createDirectory(at: directory, withIntermediateDirectories: false)
        defer { try? files.removeItem(at: directory) }
        try perform(directory)
    }

    // The staging folder is on the destination volume. Publish without replacing
    // a file created by another writer, including one outside MPX68K.
    private static func publish(_ staged: URL, to destination: URL) throws {
        guard renamex_np(staged.path, destination.path, UInt32(RENAME_EXCL)) == 0 else {
            throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO)
        }
    }

    static func install(_ package: SharpIPLROMDownload.Package, rom: URL, terms: URL) throws {
        let license = Data(package.terms.utf8)
        try stage(beside: rom) { directory in
            let stagedROM = directory.appendingPathComponent("ipl")
            let stagedTerms = directory.appendingPathComponent("terms")
            try package.iplROM.write(to: stagedROM)
            try license.write(to: stagedTerms)
            let identity = try files.attributesOfItem(atPath: stagedTerms.path)
            let reuseTerms = files.fileExists(atPath: terms.path)
            if reuseTerms {
                let metadata = try files.attributesOfItem(atPath: terms.path)
                guard metadata[.type] as? FileAttributeType == .typeRegular,
                      metadata[.size] as? Int == license.count,
                      try Data(contentsOf: terms) == license else {
                    throw SharpIPLROMDownload.Failure.conflictingTerms
                }
            } else {
                try publish(stagedTerms, to: terms)
            }
            do {
                try publish(stagedROM, to: rom)
            } catch {
                // Only roll back the file we created, never a pre-existing license.
                if !reuseTerms, sameFile(identity, terms) {
                    try files.removeItem(at: terms)
                }
                throw error
            }
        }
    }

    private static func sameFile(_ first: [FileAttributeKey: Any], _ b: URL) -> Bool {
        guard let second = try? files.attributesOfItem(atPath: b.path),
              let inode = first[.systemFileNumber] as? NSNumber,
              let device = first[.systemNumber] as? NSNumber else { return false }
        return inode == second[.systemFileNumber] as? NSNumber && device == second[.systemNumber] as? NSNumber
    }
}
