import UIKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication, configurationForConnecting session: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let config = UISceneConfiguration(name: nil, sessionRole: session.role)
        config.delegateClass = SceneDelegate.self
        return config
    }
}

final class SceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?
    func scene(_ scene: UIScene, willConnectTo session: UISceneSession,
               options connectionOptions: UIScene.ConnectionOptions) {
        guard let scene = scene as? UIWindowScene else { return }
        let label = UILabel()
        label.textAlignment = .center
        label.backgroundColor = .white
        label.textColor = .black
        label.isAccessibilityElement = true
        label.accessibilityIdentifier = "fixtureStatus"
        do {
            let fm = FileManager.default
            let docs = try fm.url(for: .documentDirectory, in: .userDomainMask,
                                  appropriateFor: nil, create: true)
            let name = ProcessInfo.processInfo.arguments.contains("XEIJROM.DAT") ? "XEIJROM.DAT" : "IPLROM.DAT"
            var bytes = [UInt8](repeating: 0, count: 1 << 20)
            bytes[0] = name == "IPLROM.DAT" ? 0x34 : 0x35
            bytes[0xC0024..<0xC002A] = ArraySlice("SCSIIN".utf8)
            bytes[0xC2000..<0xC2004] = ArraySlice("TEST".utf8)
            bytes[0xF0000..<0xF0008] = [0, 0, 0x20, 0, 0, 0xFF, 0, 0x38]
            bytes[0xF0038..<0xF003A] = [0x60, 0xFE] // branch to itself
            try Data(bytes).write(to: docs.appendingPathComponent(name), options: .atomic)
            label.text = "Files ready: " + name
        } catch {
            label.text = "Fixture write failed"
        }
        let vc = UIViewController()
        vc.view = label
        let win = UIWindow(windowScene: scene)
        win.rootViewController = vc
        win.makeKeyAndVisible()
        window = win
    }
}
