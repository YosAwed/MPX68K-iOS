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
//  self-signed), so the extracted ROM is checked against a fixed SHA-256 and
//  used only when it matches. retropc.net is the one HTTP exception in
//  Info.plist (NSAppTransportSecurity).
//

import CryptoKit
import Foundation

enum SharpIPLROMDownload {
    static let archiveURL = URL(string: "http://retropc.net/x68000/software/sharp/x68bios/X68BIOSE.LZH")!
    static let pageURL = URL(string: "http://retropc.net/x68000/software/sharp/x68bios/")!
    static let archiveName = "X68BIOSE.LZH"
    /// IPLROM.DAT in X68BIOSE.LZH: IPL-ROM 1.0, 131,072 bytes.
    static let iplROMSHA256 = "8ead1d0f4ebb9c59a7fa118596f819e191c310442a00c56ab5ec5e9e7a189677"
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
        case checksumMismatch
        case alreadyInstalled
        case cannotSave

        var errorDescription: String? {
            switch self {
            case .network(let message): return "ダウンロードできませんでした（\(message)）。"
            case .http(let status): return "サーバーがエラーを返しました（HTTP \(status)）。"
            case .tooLarge: return "ダウンロードしたファイルが想定より大きいため使いません。"
            case .archive(let message): return "アーカイブを展開できませんでした（\(message)）。"
            case .missingROM: return "アーカイブに IPLROM.DAT が入っていません。"
            case .checksumMismatch:
                return "取得した IPLROM.DAT が想定の内容と一致しないため使いません。配布ファイルが変わったか、通信途中で書き換えられた可能性があります。"
            case .alreadyInstalled:
                return "MPX68K フォルダに IPLROM.DAT が既にあります。移動または削除してからやり直してください。"
            case .cannotSave: return "MPX68K フォルダに保存できませんでした。"
            }
        }
    }

    static func download() async throws -> Package {
        var request = URLRequest(url: archiveURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
        request.setValue("MPX68K", forHTTPHeaderField: "User-Agent")
        let data: Data
        let response: URLResponse
        do {
            (data, response) = try await URLSession.shared.data(for: request)
        } catch {
            throw Failure.network(error.localizedDescription)
        }
        if let http = response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
            throw Failure.http(http.statusCode)
        }
        guard data.count <= maxArchiveSize else { throw Failure.tooLarge }
        return try extract(data)
    }

    /// Unpacks the archive and checks the ROM. Separate from the download so
    /// it can be tested against a local copy.
    static func extract(_ archiveData: Data) throws -> Package {
        let archive: LZHArchive
        do {
            archive = try LZHArchive(archiveData, maxEntrySize: maxArchiveSize)
        } catch {
            throw Failure.archive(error.localizedDescription)
        }
        guard let rom = archive.entry(named: "IPLROM.DAT")?.data else { throw Failure.missingROM }
        let digest = SHA256.hash(data: rom).map { String(format: "%02x", $0) }.joined()
        guard digest == iplROMSHA256 else { throw Failure.checksumMismatch }

        let termsEntry = archive.entries.first { $0.name.lowercased().hasSuffix(".txt") && $0.name.contains("許諾") }
            ?? archive.entries.first { $0.name.lowercased().hasSuffix(".txt") }
        let terms = termsEntry.flatMap { String(data: $0.data, encoding: .shiftJIS) }
            ?? "許諾条件は配布ページをご覧ください：\(pageURL.absoluteString)"
        return Package(iplROM: rom, terms: terms)
    }
}
