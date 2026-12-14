import Foundation

// Host checks for UnifiedROM (no ROM files needed).

func makeUnifiedROM(
    sp: UInt32 = 0x0000_2000,
    pc: UInt32 = 0x00FF_0038,
    withSCSIIn: Bool = true
) -> Data {
    var bytes = [UInt8](repeating: 0x7C, count: 0x100000)
    bytes[0xBFFFF] = 0x18
    bytes[0xC0000] = 0x21
    bytes[0xC2000] = 0x35
    bytes[0xDFFFF] = 0x47
    bytes[0xE0000] = 0x59
    bytes[0xFFFFF] = 0x60

    // Write reset vectors at $FF0000 (offset 0xF0000)
    func putU32(_ val: UInt32, at offset: Int) {
        bytes[offset + 0] = UInt8((val >> 24) & 0xFF)
        bytes[offset + 1] = UInt8((val >> 16) & 0xFF)
        bytes[offset + 2] = UInt8((val >> 8) & 0xFF)
        bytes[offset + 3] = UInt8(val & 0xFF)
    }
    putU32(sp, at: 0xF0000)
    putU32(pc, at: 0xF0004)

    if withSCSIIn {
        let sig = Array("SCSIIN".utf8)
        for (i, b) in sig.enumerated() {
            bytes[0xC0024 + i] = b
        }
    } else {
        // Ensure no accidental "SCSIIN" signature at $FC0024
        bytes[0xC0024] = 0x00
    }
    return Data(bytes)
}

func expectFailure(_ data: Data, _ problem: UnifiedROM.Problem, _ name: String) {
    guard case .failure(let got) = UnifiedROM.split(data), got == problem else {
        fatalError("FAIL: \(name)")
    }
    print("PASS: \(name)")
}

@main
struct UnifiedROMChecks {
    static func main() throws {
        // 1MB image with SCSIINROM at $FC0000-$FC1FFF: stripped to $FF while keeping $FC2000-$FDFFFF.
        let withSCSIIn = makeUnifiedROM(withSCSIIn: true)
        guard case .success(let split1) = UnifiedROM.split(withSCSIIn),
              split1.cgrom.count == 0xC0000,
              split1.extROM.count == 0x20000,
              split1.iplROM.count == 0x20000,
              split1.strippedSCSIInROM == true,
              split1.cgrom == withSCSIIn[0..<0xC0000],
              split1.extROM.prefix(0x2000).allSatisfy({ $0 == 0xFF }),
              split1.extROM.suffix(from: 0x2000) ==
                withSCSIIn[(0xC0000 + 0x2000)..<0xE0000],
              split1.iplROM == withSCSIIn[0xE0000..<UnifiedROM.size] else {
            fatalError("FAIL: 1MB XEIJROM with SCSIIN is split and $FC0000-$FC1FFF is masked")
        }
        print("PASS: 1MB XEIJROM with SCSIIN is split and $FC0000-$FC1FFF is masked")

        // 1MB image without SCSIINROM: $FC0000-$FDFFFF preserved verbatim.
        let withoutSCSIIn = makeUnifiedROM(withSCSIIn: false)
        guard case .success(let split2) = UnifiedROM.split(withoutSCSIIn),
              split2.strippedSCSIInROM == false,
              split2.extROM == withoutSCSIIn[0xC0000..<0xE0000] else {
            fatalError("FAIL: 1MB XEIJROM without SCSIIN preserves $FC0000-$FDFFFF verbatim")
        }
        print("PASS: 1MB XEIJROM without SCSIIN preserves $FC0000-$FDFFFF verbatim")

        expectFailure(Data(repeating: 0xAA, count: 0x20000), .wrongSize(0x20000),
                      "128KB standard IPLROM size is rejected")
        expectFailure(Data(repeating: 0xFF, count: UnifiedROM.size), .blank,
                      "blank 1MB image is rejected")
        expectFailure(makeUnifiedROM(sp: 0, pc: 0x00FF_0038), .invalidVectors(sp: 0, pc: 0x00FF_0038),
                      "zero SP vector is rejected")
        expectFailure(makeUnifiedROM(sp: 0x0000_2000, pc: 0x0010_0000), .invalidVectors(sp: 0x0000_2000, pc: 0x0010_0000),
                      "out-of-ROM PC vector is rejected")
        expectFailure(makeUnifiedROM(sp: 0x0000_2000, pc: 0x00FF_0039), .invalidVectors(sp: 0x0000_2000, pc: 0x00FF_0039),
                      "odd PC vector is rejected")

        // Files/app picker: test both names, precedence, and non-destructive import.
        let fm = FileManager.default
        let folder = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: folder) }
        let legacy = folder.appendingPathComponent("IPLROM.DAT")
        let cg = folder.appendingPathComponent("CGROM.DAT")
        let named = folder.appendingPathComponent("XEIJROM.DAT")
        let source = folder.appendingPathComponent("picker")
        try fm.createDirectory(at: source, withIntermediateDirectories: true)
        let alias = source.appendingPathComponent("iplrom.dat")
        let oldIPL = Data(repeating: 0xA5, count: 0x20000)
        try oldIPL.write(to: legacy)
        try split1.cgrom.write(to: cg)
        try withSCSIIn.write(to: alias)
        guard UnifiedROM.candidate(in: [legacy, cg]) == nil,
              UnifiedROM.candidate(in: [alias]) == alias else {
            fatalError("FAIL: distinguish a 128 KiB IPL from a full-size IPL")
        }
        try UnifiedROM.importImage(alias, into: folder)
        guard UnifiedROM.candidate(in: [legacy, cg, named]) == named,
              UnifiedROM.candidate(in: [alias, named]) == named,
              try UnifiedROM.read(named).image == split1,
              try Data(contentsOf: legacy) == oldIPL,
              try Data(contentsOf: cg) == split1.cgrom else {
            fatalError("FAIL: prefer the named image and keep split files")
        }
        do {
            try makeUnifiedROM(sp: 0).write(to: alias)
            try UnifiedROM.importImage(alias, into: folder)
            fatalError("FAIL: invalid import succeeded")
        } catch UnifiedROM.Problem.invalidVectors {
            guard try Data(contentsOf: named) == withSCSIIn else {
                fatalError("FAIL: invalid import replaced the previous image")
            }
        }
        print("PASS: single-file import, legacy fallback, preference, invalid image rejection")

        // The legacy folder already contains IPLROM.DAT and XEIJROM.DAT.
        let canonical = folder.appendingPathComponent("MPX68K")
        try fm.createDirectory(at: canonical, withIntermediateDirectories: true)
        let newIPL = canonical.appendingPathComponent("IPLROM.DAT")
        let newNamed = canonical.appendingPathComponent("XEIJROM.DAT")
        func selected() -> URL? {
            UnifiedROM.firstImage(in: [canonical, folder]) { directory, name in
                let file = directory.appendingPathComponent(name)
                return fm.isReadableFile(atPath: file.path) ? file : nil
            }
        }
        try withoutSCSIIn.write(to: newNamed)
        guard selected() == newNamed else { fatalError("FAIL: legacy IPL sibling shadows XEIJROM.DAT") }
        try withSCSIIn.write(to: newIPL)
        guard selected() == newNamed else { fatalError("FAIL: same-folder XEIJROM.DAT priority") }
        try fm.removeItem(at: newNamed)
        guard selected() == newIPL else { fatalError("FAIL: legacy XEIJROM.DAT shadows full IPL") }
        try oldIPL.write(to: newIPL)
        guard selected() == named else { fatalError("FAIL: legacy XEIJROM.DAT fallback") }
        try fm.removeItem(at: named)
        try withSCSIIn.write(to: legacy)
        guard selected() == legacy else { fatalError("FAIL: legacy full IPL fallback") }
        print("PASS: directory priority for both full ROM names and legacy fallback")

        // Usability is a content check, not a name/size check: a corrupt
        // XEIJROM.DAT is still picked by name, but must not count as usable
        // (FileSystem falls back to the split pair in that case).
        let brokenDir = folder.appendingPathComponent("broken")
        try fm.createDirectory(at: brokenDir, withIntermediateDirectories: true)
        let broken = brokenDir.appendingPathComponent("XEIJROM.DAT")
        try makeUnifiedROM(sp: 0).write(to: broken)
        guard UnifiedROM.candidate(in: [broken]) == broken,
              !UnifiedROM.isUsableImage(at: broken),
              UnifiedROM.isUsableImage(at: legacy) else {
            fatalError("FAIL: corrupt XEIJROM.DAT is not usable")
        }
        print("PASS: corrupt XEIJROM.DAT is picked by name but not usable")

        // A corrupt 1 MiB IPLROM.DAT is picked as a unified image too, but it
        // is not a split IPL either: FileSystem must report it as missing so
        // a selected 128 KiB IPLROM.DAT replaces it.
        let brokenIPL = brokenDir.appendingPathComponent("IPLROM.DAT")
        try makeUnifiedROM(sp: 0).write(to: brokenIPL)
        guard UnifiedROM.candidate(in: [brokenIPL]) == brokenIPL,
              !UnifiedROM.isUsableImage(at: brokenIPL),
              !UnifiedROM.isSplitIPLSize(at: brokenIPL),
              !UnifiedROM.isSplitIPLSize(at: legacy),
              UnifiedROM.isSplitIPLSize(at: newIPL) else {
            fatalError("FAIL: full-size IPLROM.DAT is not a split IPL")
        }
        print("PASS: corrupt 1 MiB IPLROM.DAT is neither usable nor a split IPL")
    }
}
