import CryptoKit
import Foundation

/// An opt-in patch to the loaded 68000 program. Call between emulation steps on
/// the main thread. All addresses refer to RAM in the observed System disk version.
enum GeographSealLink {
    enum Version: String {
        case original = "0933869b6aa8eb3ee01a73d40624ef32c38c77f26f7330370ab47fc134edcc47"
        case caller = "6a6fbae05870da670dca2ba21c2787392d923de65142cf1d96a538120a63d418"
        case listener = "11e557589812deea2483b6f3b94dd56f05b506ccb0b1d2a6ae21e12f471117e3"
    }

    static func loadedVersion() -> Version? {
        // Fingerprint the handshake (including the O/K/Q constants) and its caller.
        guard X68000_Monitor_ReadW(0x8bab4) == 0x48e7 else { return nil }
        var code = Data()
        for range: Range<UInt32> in [0x8bab4..<0x8bbca, 0x8afaa..<0x8afbc] {
            for address in stride(from: range.lowerBound, to: range.upperBound, by: 2) {
                let word = X68000_Monitor_ReadW(address)
                code.append(UInt8(word >> 8))
                code.append(UInt8(truncatingIfNeeded: word))
            }
        }
        let digest = SHA256.hash(data: code).map { String(format: "%02x", $0) }.joined()
        return Version(rawValue: digest)
    }

    static func prepare(isCaller: Bool) -> Bool {
        guard let current = loadedVersion() else { return false }
        if current == (isCaller ? .caller : .listener) { return true }

        // Both ends retain the game's serial driver, cancel and cable-status checks.
        // Caller repeatedly sends O until the listener's single K, then sends Q.
        // Listener waits for the first O, sends K once, and ignores extra O until Q.
        X68000_Monitor_WriteW(0x8baca, 0x6000) // BRA.W to the role's entry point
        X68000_Monitor_WriteW(0x8bacc, isCaller ? 0x003c : 0x000e)
        X68000_Monitor_WriteW(0x8bb04, 0x6000) // DBF -> BRA.W: keep waiting for first O
        X68000_Monitor_WriteW(0x8bb60, 0x0001) // CMP.W #1,D2: one K completes the caller's probe
        X68000_Monitor_WriteW(0x8bb96, 0xffe2) // BMI.W $8bb78: empty after K, keep waiting
        X68000_Monitor_WriteW(0x8bb9e, 0x60d8) // BRA.S $8bb78: non-Q after K, keep waiting
        X68000_Monitor_WriteW(0x8afb6, 0x6004) // Skip RX flush: first payload may already follow Q
        return true
    }
}
