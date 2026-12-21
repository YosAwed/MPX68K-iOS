import Foundation

/// XEiJ unified images (MPX68K e50feef), also accepted as a 1 MiB IPLROM.DAT.
/// The full X68000 `$F00000-$FFFFFF` ROM address space:
/// - `$F00000-$FBFFFF` (`0x00000-0xBFFFF`, 768KB): CGROM
/// - `$FC0000-$FDFFFF` (`0xC0000-0xDFFFF`, 128KB): Extended ROM
///   (`$FC0000-$FC1FFF`: optional SCSIINROM, `$FC2000-$FDFFFF`: ROM Human /
///    ROM FLOAT / ROM Debugger)
/// - `$FE0000-$FFFFFF` (`0xE0000-0xFFFFF`, 128KB): IPLROM + BIOS
enum UnifiedROM {
    static let filename = "XEIJROM.DAT"
    static let size = 0x100000
    static let cgromOffset = 0x00000
    static let cgromSize = 0xC0000
    static let extRomOffset = 0xC0000
    static let extRomSize = 0x20000
    static let iplRomOffset = 0xE0000
    static let iplRomSize = 0x20000

    static let scsiInRomSize = 0x2000
    static let scsiInSignatureOffset = 0x24
    static let scsiInSignature = Array("SCSIIN".utf8)

    struct SplitImage: Equatable {
        let cgrom: Data
        let extROM: Data
        let iplROM: Data
        let strippedSCSIInROM: Bool
    }

    enum Problem: LocalizedError, Equatable {
        case wrongSize(Int)
        case blank
        case invalidVectors(sp: UInt32, pc: UInt32)

        var errorDescription: String? {
            switch self {
            case .wrongSize(let actual):
                return "XEiJ 統合 ROM のサイズが不正です。1,048,576 バイト必要です（実際: \(actual) バイト）。"
            case .blank:
                return "XEiJ 統合 ROM が空または未初期化です。"
            case .invalidVectors:
                return "XEiJ 統合 ROM のリセットベクタが不正です。"
            }
        }
    }

    /// The named image wins even if a split pair was selected alongside it.
    /// An ordinary 128 KiB IPLROM.DAT must continue to use the split-file path.
    static func candidate(in urls: [URL]) -> URL? {
        if let named = urls.first(where: { $0.lastPathComponent.uppercased() == filename }) {
            return named
        }
        return urls.first { url in
            url.lastPathComponent.uppercased() == "IPLROM.DAT" &&
                (try? fileSize(of: url)) == size
        }
    }

    /// Exhaust both supported names in Documents/MPX68K before looking in
    /// legacy locations. A split IPL in another directory must not redirect us.
    static func firstImage(in directories: [URL], find: (URL, String) -> URL?) -> URL? {
        for directory in directories {
            if let named = find(directory, filename) { return named }
            if let ipl = find(directory, "IPLROM.DAT"), let full = candidate(in: [ipl]) {
                return full
            }
        }
        return nil
    }

    /// True when `url` holds a complete image that `read` can split.
    /// Name and size alone are not enough: a corrupt XEIJROM.DAT must not
    /// shadow a working split IPLROM.DAT/CGROM.DAT pair.
    static func isUsableImage(at url: URL) -> Bool {
        (try? read(url)) != nil
    }

    /// True when `url` has the size of a split IPLROM.DAT (128 KiB). A 1 MiB
    /// IPLROM.DAT is a unified image and cannot stand in for the split IPL.
    static func isSplitIPLSize(at url: URL) -> Bool {
        (try? fileSize(of: url)) == iplRomSize
    }

    /// The size on disk now. URL.resourceValues caches per URL instance on Apple
    /// platforms, so a file replaced after a size check would keep its old size.
    static func fileSize(of url: URL) throws -> Int {
        let attributes = try FileManager.default.attributesOfItem(atPath: url.path)
        return (attributes[.size] as? NSNumber)?.intValue ?? 0
    }

    /// Check the size before allocating, and validate the same bytes we import.
    static func read(_ url: URL) throws -> (data: Data, image: SplitImage) {
        let length = try fileSize(of: url)
        guard length == size else { throw Problem.wrongSize(length) }
        let data = try Data(contentsOf: url)
        return (data, try split(data).get())
    }

    /// Always store the full image under its own name so we never replace
    /// an existing 128 KiB IPLROM.DAT when the picker asks for a missing CGROM.
    static func importImage(_ url: URL, into directory: URL) throws {
        let (data, _) = try read(url)
        try data.write(to: directory.appendingPathComponent(filename), options: .atomic)
    }

    static func split(_ data: Data) -> Result<SplitImage, Problem> {
        guard data.count == size else {
            return .failure(.wrongSize(data.count))
        }
        let bytes = [UInt8](data)
        if let first = bytes.first, !bytes.contains(where: { $0 != first }) {
            return .failure(.blank)
        }

        // Verify 68000 reset vectors at $FF0000 (offset 0xF0000): SSP and PC.
        let sp = readBigEndianUInt32(bytes, at: 0xF0000)
        let pc = readBigEndianUInt32(bytes, at: 0xF0004)
        let validSP = sp != 0 && sp != 0xFFFF_FFFF
        let validPC = pc >= 0x00FC_0000 && pc <= 0x00FF_FFFF && (pc & 1) == 0
        guard validSP && validPC else {
            return .failure(.invalidVectors(sp: sp, pc: pc))
        }

        let cgrom = Data(bytes[cgromOffset..<(cgromOffset + cgromSize)])
        var extBytes = Array(bytes[extRomOffset..<(extRomOffset + extRomSize)])
        let iplROM = Data(bytes[iplRomOffset..<(iplRomOffset + iplRomSize)])

        // MPX68K emulates a SASI motherboard ($E9602D reads 0x00) plus optional
        // external CZ-6BS1 SCSI at $EA0000. XEiJ IPLROM 1.6 checks $FC0024 on
        // SASI machines and halts with "SCSIINROM is not required" if "SCSIIN"
        // is present. Clear only the 8KB $FC0000-$FC1FFF built-in SCSI ROM
        // window to $FF so ROM Human / FLOAT / Debugger in $FC2000-$FDFFFF stay
        // intact.
        var strippedSCSIInROM = false
        if hasSignature(scsiInSignature, in: extBytes, at: scsiInSignatureOffset) {
            for i in 0..<scsiInRomSize {
                extBytes[i] = 0xFF
            }
            strippedSCSIInROM = true
        }

        return .success(SplitImage(
            cgrom: cgrom,
            extROM: Data(extBytes),
            iplROM: iplROM,
            strippedSCSIInROM: strippedSCSIInROM
        ))
    }

    private static func readBigEndianUInt32(_ bytes: [UInt8], at offset: Int) -> UInt32 {
        (UInt32(bytes[offset]) << 24) |
        (UInt32(bytes[offset + 1]) << 16) |
        (UInt32(bytes[offset + 2]) << 8) |
        UInt32(bytes[offset + 3])
    }

    private static func hasSignature(_ sig: [UInt8], in bytes: [UInt8], at offset: Int) -> Bool {
        bytes.count >= offset + sig.count && Array(bytes[offset..<(offset + sig.count)]) == sig
    }
}
