//
//  AppDelegate.swift
//  MPX68K for iOS
//
//  Created by GOROman on 2020/03/28.
//  Copyright © 2020 GOROman. All rights reserved.
//

import UIKit
import AVFoundation

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        BundledDisks.installIfNeeded()
        configureAudioSession()
        // The toggle is changed in the Settings app, so look at it again on every return.
        NotificationCenter.default.addObserver(forName: UIApplication.didBecomeActiveNotification,
                                               object: nil, queue: .main) { [weak self] _ in
            self?.configureAudioSession()
        }
        // The session is back to its defaults then: set it up before the audio unit is rebuilt.
        NotificationCenter.default.addObserver(forName: AVAudioSession.mediaServicesWereResetNotification,
                                               object: nil, queue: .main) { [weak self] _ in
            self?.configureAudioSession {
                NotificationCenter.default.post(name: AudioStream.sessionWasRebuilt, object: nil)
            }
        }
        SoundFontDownload.shared.reconnect()
        return true
    }

    func application(_ application: UIApplication, handleEventsForBackgroundURLSession identifier: String,
                     completionHandler: @escaping () -> Void) {
        guard identifier == SoundFontDownload.sessionIdentifier else { return completionHandler() }
        SoundFontDownload.shared.backgroundCompletion = completionHandler
    }

    func application(_ application: UIApplication, configurationForConnecting connectingSceneSession: UISceneSession, options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        UISceneConfiguration(name: "Default Configuration", sessionRole: connectingSceneSession.role)
    }

    func applicationWillTerminate(_ application: UIApplication) {
        for case let windowScene as UIWindowScene in application.connectedScenes {
            (windowScene.delegate as? SceneDelegate)?.saveState()
        }
    }

    /// AVAudioSession の設定は同期呼び出しで、メディアサーバーの応答待ちでブロックすることがある
    /// （Xcode の Thread Performance Checker が「AVAudioSession Hang Risk」として警告する）。
    /// 起動中のメインスレッドを止めないよう、専用のシリアルキューで行う。
    private static let audioSessionQueue = DispatchQueue(label: "MPX68K.audioSession", qos: .userInitiated)

    private func configureAudioSession(completion: (() -> Void)? = nil) {
        let background = GameScene.backgroundContinuationEnabled
        Self.audioSessionQueue.async {
            let session = AVAudioSession.sharedInstance()
            do {
                // 「バックグラウンドでも再生を継続」がオンの時だけ .playback にする
                // （UIBackgroundModes/audio と組み合わせてバックグラウンドで鳴らせるが、消音モードでも鳴る）。
                // オフの時は .ambient のままにして、消音モードで音を止める。
                // どちらも他のアプリの音とは混在させる。
                let category: AVAudioSession.Category = background ? .playback : .ambient
                if session.category != category {
                    try session.setCategory(category, mode: .default, options: [.mixWithOthers])
                }
                // ハードウェア側のバッファを小さくして音声遅延を抑える
                try session.setPreferredIOBufferDuration(0.005)
                try session.setActive(true)
            } catch {
                errorLog("Audio session setup failed: \(error)", category: .audio)
            }
            if let completion { DispatchQueue.main.async(execute: completion) }
        }
    }
}
