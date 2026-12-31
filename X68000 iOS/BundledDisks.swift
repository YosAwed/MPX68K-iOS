//
//  BundledDisks.swift
//  MPX68K for iOS
//
//  The disks that come with the app. They are copied to Documents/MPX68K, so
//  they show up in the disk library, can be written to, and are remounted at the
//  next launch like any other disk.
//

import Foundation

enum BundledDisks {

    /// Resource name (.xdf) in the app and file name in the disk library.
    static let disks: [(resource: String, fileName: String)] = [
        ("tankduel", "TANKDUEL.xdf"),
        ("harborraid", "HARBOR RAID.xdf"),
        ("miditest", "MIDITEST.xdf"),
    ]

    private static let installedDefaultsKey = "InstalledBundledDisks_v1"

    /// Copies each disk once per installation. A disk the user deletes stays deleted, and a
    /// file that already has the name (in any letter case) is never overwritten.
    static func installIfNeeded(into folder: URL? = DiskLibraryViewController.libraryFolder,
                                defaults: UserDefaults = .standard, bundle: Bundle = .main) {
        var installed = Set(defaults.stringArray(forKey: installedDefaultsKey) ?? [])
        let pending = disks.filter { !installed.contains($0.resource) }
        guard !pending.isEmpty, let folder else { return }

        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let existing = Set(try FileManager.default.contentsOfDirectory(atPath: folder.path).map { $0.lowercased() })
            for disk in pending {
                if !existing.contains(disk.fileName.lowercased()) {
                    guard let source = bundle.url(forResource: disk.resource, withExtension: "xdf") else {
                        errorLog("Bundled disk \(disk.resource).xdf is missing", category: .fileSystem)
                        continue
                    }
                    try FileManager.default.copyItem(at: source, to: folder.appendingPathComponent(disk.fileName))
                }
                installed.insert(disk.resource)
                defaults.set(installed.sorted(), forKey: installedDefaultsKey)
            }
        } catch {
            // Not recorded as installed, so the next launch tries again.
            errorLog("Failed to install the bundled disks", error: error, category: .fileSystem)
        }
    }
}
