//
//  GameViewController.swift
//  MPX68K for iOS
//
//  Created by GOROman on 2020/03/28.
//  Copyright © 2020 GOROman. All rights reserved.
//

import UIKit
import SpriteKit
import UniformTypeIdentifiers

// "Cannot find 'UIArrangementViewController' / 'UIHinge' in scope" below means that the SDK is
// too old: build with the iOS 27.1 SDK or later (Xcode 27.1+). Don't put that code behind
// #if canImport: an older SDK then leaves it out and still builds an app, which stays full
// screen when partially folded. (Nor add an #error on canImport: Xcode's dependency scan
// takes the APIs for missing even when the SDK has them.)

final class GameViewController: UIViewController {

    /// FileSystem から起動メディアの確認を依頼するための参照（macOS 版と同じ名前）。
    private(set) static weak var shared: GameViewController?

    private(set) var gameScene: GameScene?

    /// シーン接続時に渡されたディスクイメージ。最初の表示後に読み込む。
    var pendingURLs: [URL] = []

    /// 起動メディアが無い状態でディスクを受け取ったら、読み込み完了後にリセットして起動する。
    private var resetWhenBootMediaReady = false
    /// True until the first boot disk of this launch is in, or the user dismissed the prompt for one.
    /// Only that first disk may reset the machine by itself (the IPL has given up waiting by then);
    /// changing disks later never does, not even through an empty drive.
    private var awaitsFirstBootDisk = true
    private var didPromptForBootMedia = false

    // MARK: Touch input
    private enum InputMode {
        case mouse   // トラックパッド風マウス
        case pad     // 仮想ジョイスティック
    }
    /// Settings.bundle の「virtual_pad」と共有する
    private static let virtualPadDefaultsKey = "virtual_pad"
    /// The D-pad sends cursor keys instead of joystick directions.
    private static let padCursorKeysDefaultsKey = "virtual_pad_cursor_keys"
    private var touchMouse: TouchMouseController?
    private let virtualPad = VirtualPadView()
    private let inputModeButton = UIButton(type: .system)
    private let trackpad = TrackpadSurfaceView()
    private let soundMonitor = SoundMonitorView()
    private let fullKeyboard = X68KeyboardView()
    /// Inner display (fully open or partially folded) held upright. The lower part then
    /// shows the keyboard, the pad, the trackpad or the sound monitor, as chosen with `innerPanelPicker`.
    private var isUprightInnerDisplay = false {
        didSet { if isUprightInnerDisplay != oldValue { applyInputMode() } }
    }
    private var innerPanel = InnerPanel.saved {
        didSet {
            guard innerPanel != oldValue else { return }
            InnerPanel.saved = innerPanel
            applyInputMode()
        }
    }
    private let innerPanelPicker = InnerPanelPicker()
    /// Shows the keyboard where there is no `innerPanelPicker`: iPhone, iPad in landscape, book posture.
    private let keyboardButton = UIButton(type: .system)
    private var showsKeyboard = false {
        didSet { if showsKeyboard != oldValue { applyInputMode() } }
    }
    /// FDD / HDD lamps and the keyboard LEDs above the on-screen keyboard.
    private let lampStrip = StatusLampStripView()
    /// Both drives and the hard disk, on the panel's side of the fold in the book posture.
    private let driveBay = DriveBayView()
    private let padOutputButton = UIButton(type: .system)
    private let diskButton = UIButton(type: .system)
    private let topButtonRow = UIStackView()
    private var padUsesCursorKeys = UserDefaults.standard.bool(forKey: GameViewController.padCursorKeysDefaultsKey)
    /// Joystick port 1 is a CYBER STICK in analog mode; its throttle follows the hinge.
    private static let cyberStickDefaultsKey = "ios_cyber_stick"
    private var usesCyberStick = UserDefaults.standard.bool(forKey: GameViewController.cyberStickDefaultsKey) {
        didSet {
            guard usesCyberStick != oldValue else { return }
            UserDefaults.standard.set(usesCyberStick, forKey: Self.cyberStickDefaultsKey)
            applyCyberStick()
        }
    }
    /// Reads the letters an 8BitDo Zero 2 types in keyboard mode as joystick input.
    /// A setting, because iOS does not tell its keys from a real keyboard's.
    private static let zero2PadDefaultsKey = "ios_zero2_keyboard_pad"
    private var usesZero2Pad = UserDefaults.standard.bool(forKey: GameViewController.zero2PadDefaultsKey) {
        didSet {
            UserDefaults.standard.set(usesZero2Pad, forKey: Self.zero2PadDefaultsKey)
            gameScene?.joycontroller?.keyboardPad = []
        }
    }
    /// Last hinge angle in degrees while open (nil: no hinge).
    private var hingeDegrees: CGFloat?
    private var currentThrottle: UInt8 = 0x80
    private let throttleHUD = ThrottleHUDView()
    private let linkNotice = LinkNoticeView()
    private var geographSealTimer: Timer?
    private var lastPadBits: UInt8 = 0

    // MARK: Layout
    private let screenController = ScreenViewController()
    private let controlPanel = ControlPanelViewController()
    /// iPhone Duo partially folded: the control panel has its own side of the fold.
    private var isSplit = false {
        didSet { if isSplit != oldValue { applyInputMode() } }
    }
    /// iPhone Duo partially folded like a book (fold runs top to bottom): screen on one
    /// side, the drive bay and the pad / trackpad on the other.
    private var isBookPosture = false {
        didSet { if isBookPosture != oldValue { applyInputMode() } }
    }
    /// Area of the control panel the controls may use.
    private let controlArea = UILayoutGuide()
    /// Part of the control area for the keyboard, pad or trackpad (below the buttons,
    /// or below the drive bay in the book posture).
    private let surfaceArea = UILayoutGuide()
    private var surfaceTopToButtons: NSLayoutConstraint?
    private var surfaceTopToDriveBay: NSLayoutConstraint?
    private var keyboardTopToSurface: NSLayoutConstraint?
    /// Landscape: the keyboard takes the lower half and the screen shrinks above it.
    private var keyboardLowerHalf: NSLayoutConstraint?
    private var controlAreaTopToPanel: NSLayoutConstraint?
    private var controlAreaTopToScreen: NSLayoutConstraint?
    /// Portrait without a fold split: screen at the top, controls in the space below.
    private var stacksControlsBelowScreen = false {
        didSet {
            guard stacksControlsBelowScreen != oldValue else { return }
            screenController.alignsToTop = stacksControlsBelowScreen
            controlAreaTopToPanel?.isActive = !stacksControlsBelowScreen
            controlAreaTopToScreen?.isActive = stacksControlsBelowScreen
        }
    }
    private var inputMode: InputMode = .mouse {
        didSet { applyInputMode() }
    }

    // MARK: Hardware keyboard state
    /// Key code sent for each held host key, so the matching key-up is sent.
    private var pressedKeyCodes: [UIKeyboardHIDUsage: UInt32] = [:]
    private var physicalShiftKeys: Set<UIKeyboardHIDUsage> = []
    /// SHIFT state as last sent to the X68000.
    private var x68ShiftDown = false
    private weak var bootMediaAlert: UIAlertController?
    private var documentPickerHandler: DocumentPickerHandler?
    /// 画面表示前に要求されたダイアログ（viewDidAppear で表示する）
    private var pendingPresentations: [() -> Void] = []

    private static let diskContentTypes: [UTType] = [
        UTType("NANKIN.X68000.1.FDD"),
        UTType("NANKIN.X68000.1.HDD"),
    ].compactMap { $0 }

    override func loadView() {
        view = UIView(frame: .zero)
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        GameViewController.shared = self
        view.backgroundColor = .black

        setUpLayout()
        controlPanel.onLayout = { [weak self] in self?.updateLayoutState() }
        screenController.onLayout = { [weak self] in self?.updateLayoutState() }

        let skView = screenController.skView
        skView.ignoresSiblingOrder = true

        let scene = GameScene.newGameScene()
        gameScene = scene
        SoundFontDownload.shared.onFinish = { [weak self] in self?.soundFontDownloadFinished($0) }
        screenController.setAspectRatio(scene.size)
        skView.presentScene(scene)
        // GameScene.sks は macOS 版と共有しているため、タイトルの表記だけ差し替える
        scene.enumerateChildNodes(withName: "//*") { node, _ in
            if let label = node as? SKLabelNode, label.text == "for macOS" {
                label.text = "for iOS"
            }
        }

        setUpTouchInput(on: skView)
        setUpHingeEffect()
        setUpThrottleHUD()
        setUpLinkNotice()
        applyCyberStick()

        NotificationCenter.default.addObserver(
            self, selector: #selector(diskImageLoadFinished(_:)),
            name: .diskImageLoadFinished, object: nil)
        // 起動時の自動マウント（前回状態の復元）完了
        NotificationCenter.default.addObserver(
            self, selector: #selector(diskImageLoadFinished(_:)),
            name: .diskImageLoaded, object: nil)
    }

    override var canBecomeFirstResponder: Bool { true }

    /// ハードウェアキー入力（pressesBegan）を受けるため first responder になっているが、文字入力欄ではない。
    /// それでもディスクメニューを開くとシステムがソフトウェアキーボードを出してしまうので、
    /// 空の inputView を返してキーボードの代わりに何も表示させない（X68000 のキー入力は画面上のキーボードで行う）。
    private let noSoftwareKeyboard = UIView(frame: .zero)
    override var inputView: UIView? { noSoftwareKeyboard }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        updateLayoutState()
    }

    /// Derives split / stacking / keyboard state from where the arrangement put the panes.
    /// Runs after this view and after either pane lays out: going from partially folded to
    /// fully open keeps the window size, so only the panes move and this view's
    /// viewDidLayoutSubviews may not run (or runs before the panes reach their new frames).
    private func updateLayoutState() {
        guard isViewLoaded, controlPanel.isViewLoaded, screenController.isViewLoaded,
              view.bounds.width > 0, view.bounds.height > 0 else { return }
        let wasSplit = isSplit
        let wasStacked = stacksControlsBelowScreen
        let wasUpright = isUprightInnerDisplay
        let wasBook = isBookPosture
        // Overlaid, the panel covers the screen; split by the fold, they don't overlap.
        let panelFrame = controlPanel.view.convert(controlPanel.view.bounds, to: view)
        let screenFrame = screenController.view.convert(screenController.view.bounds, to: view)
        let split = !panelFrame.intersects(screenFrame.insetBy(dx: 1, dy: 1))
        let isPortrait = view.bounds.height > view.bounds.width
        // The inner display's short side is well over 600 pt; the outer display's is not.
        let screenBounds = view.window?.windowScene?.screen.bounds ?? .zero
        let isInnerDisplay = min(screenBounds.width, screenBounds.height) >= 600
        // Side by side (fold from top to bottom) is the book posture; one above the
        // other (fold from side to side) is the L-shaped / laptop posture.
        let sideBySide = panelFrame.minX >= screenFrame.maxX - 1 || panelFrame.maxX <= screenFrame.minX + 1
        let book = split && sideBySide
        let upright = isPortrait && isInnerDisplay
        if (split != wasSplit || book != wasBook || upright != wasUpright), view.window != nil {
            // Folding or unfolding: cross-fade the panel into its new arrangement.
            let fade = CATransition()
            fade.type = .fade
            fade.duration = 0.3
            controlPanel.view.layer.add(fade, forKey: "posture")
            // The pad is not inside the panel; fade it along with it.
            virtualPad.layer.add(fade, forKey: "posture")
        }
        isSplit = split
        stacksControlsBelowScreen = !split && isPortrait
        isBookPosture = book
        isUprightInnerDisplay = upright
        if isSplit != wasSplit || stacksControlsBelowScreen != wasStacked
            || isUprightInnerDisplay != wasUpright || isBookPosture != wasBook {
            // The didSet handlers ran one by one; apply once more with everything current.
            applyInputMode()
            // Constraints changed from inside a pane's layout pass; lay out again.
            controlPanel.view.setNeedsLayout()
            screenController.view.setNeedsLayout()
            view.setNeedsLayout()
        }
        layoutVirtualPad()
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        becomeFirstResponder()
        setNeedsUpdateOfScreenEdgesDeferringSystemGestures()
        gameScene?.updatePreferredFrameRateIfNeeded()
        // シーン内の入力モード表示は macOS 向け。iOS では右上のボタンで切り替える。
        gameScene?.childNode(withName: "//InputModeButton")?.removeFromParent()
        let urls = pendingURLs
        pendingURLs.removeAll()
        urls.forEach(load)

        let presentations = pendingPresentations
        pendingPresentations.removeAll()
        presentations.forEach { $0() }

        #if DEBUG && targetEnvironment(simulator)
        runDebugLaunchOptions()
        #endif
    }

    #if DEBUG && targetEnvironment(simulator)
    private var debugLaunchOptionsDone = false

    /// Launch options for testing two simulators against each other (Debug builds in the simulator only):
    ///   -debugBootDisk <file in Documents/MPX68K>   boot from this floppy, with the hard disk detached
    ///   -debugBootDisk2 <file in Documents/MPX68K>  also put this floppy in drive 1
    /// With either option, Documents/MPX68K/debug-input.txt is read and deleted whenever it appears, so a
    /// script can drive the X68000 (touches sent to the simulator are unreliable). One command per line,
    /// half a second apart, numbers in hex: "joy <bits> [ms]" (joystick 1, held 0.2 s or the given time), "scan <X68000 scancode>"
    /// (key, held 0.15 s), "fdd0 <file>" / "fdd1 <file>" (put a floppy in that drive), "eject0" / "eject1", "cpu" (print the registers and the code at PC), "dump <address> <length>"
    /// (guest memory to dump-<address>.bin), "wait" (nothing).
    ///   -debugRS232CLink YES                        plug in the RS-232C cross cable and log the port to stdout
    private func runDebugLaunchOptions() {
        guard !debugLaunchOptionsDone else { return }
        debugLaunchOptionsDone = true
        let defaults = UserDefaults.standard
        if defaults.bool(forKey: "debugRS232CLink") {
            startRS232CLink()
            Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { _ in
                let port = RS232CLink.portSummary()
                let tx = SCC_LinkGetInfo(Int32(SCC_LINK_INFO_TX_CHARS.rawValue))
                let rx = SCC_LinkGetInfo(Int32(SCC_LINK_INFO_RX_CHARS.rawValue))
                print("RS232C \(RS232CLink.shared.state) \(port.settings) \(port.lines) tx=\(tx) rx=\(rx)")
            }
        }
        if defaults.bool(forKey: "debugRS232CLink") || defaults.string(forKey: "debugBootDisk") != nil,
           let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first {
            let input = documents.appendingPathComponent("MPX68K").appendingPathComponent("debug-input.txt")
            Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
                guard let script = try? String(contentsOf: input, encoding: .utf8) else { return }
                try? FileManager.default.removeItem(at: input)
                var delay = 0.0
                for line in script.split(separator: "\n") {
                    let words = line.split(separator: " ")
                    let value = words.count > 1 ? UInt32(words[1], radix: 16) ?? 0 : 0
                    let file = words.count > 1 ? input.deletingLastPathComponent().appendingPathComponent(String(words[1])) : input
                    DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
                        switch words.first {
                        case "cpu":
                            // Where the 68000 is: registers and the code at PC, to stdout.
                            var cpu = X68000MonitorCPUState()
                            X68000_Monitor_GetCPUState(&cpu)
                            let code = (0..<12).map { String(format: "%04X", X68000_Monitor_ReadW(cpu.pc &+ UInt32($0 * 2))) }
                            let d = withUnsafeBytes(of: cpu.d) { Array($0.bindMemory(to: UInt32.self)) }
                            let a = withUnsafeBytes(of: cpu.a) { Array($0.bindMemory(to: UInt32.self)) }
                            print(String(format: "CPU pc=%06X sr=%04X", cpu.pc, cpu.sr),
                                  "d=" + d.map { String(format: "%08X", $0) }.joined(separator: ","),
                                  "a=" + a.map { String(format: "%08X", $0) }.joined(separator: ","),
                                  "code=" + code.joined(separator: " "))
                        case "dump":
                            // "dump <address> <length>" (hex, up to the 16 MB address space): guest memory to dump-<address>.bin.
                            guard words.count > 2, let count = UInt32(words[2], radix: 16), count <= 0x100_0000 else {
                                print("DUMP usage: dump <address> <length>")
                                break
                            }
                            let bytes = (0..<count).map { offset -> UInt8 in
                                let address = value &+ offset
                                let word = X68000_Monitor_ReadW(address & ~1)
                                return UInt8(truncatingIfNeeded: address & 1 == 0 ? word >> 8 : word)
                            }
                            let out = input.deletingLastPathComponent().appendingPathComponent("dump-\(words[1]).bin")
                            do {
                                try Data(bytes).write(to: out)
                                print("DUMP \(words[1]) \(count) -> \(out.lastPathComponent)")
                            } catch {
                                print("DUMP \(words[1]) failed: \(error)")
                            }
                        case "eject0":
                            X68000_EjectFDD(0)
                        case "eject1":
                            X68000_EjectFDD(1)
                        case "fdd0":
                            _ = self?.gameScene?.loadFDDToDrive(url: file, drive: 0)
                        case "fdd1":
                            _ = self?.gameScene?.loadFDDToDrive(url: file, drive: 1)
                        case "joy":
                            X68000_Joystick_Set(0, UInt8(truncatingIfNeeded: value))
                            // Optional second number: how long to hold, in milliseconds (hex). Menus that
                            // auto-repeat need a short press to move one step.
                            let hold = words.count > 2 ? Double(UInt32(words[2], radix: 16) ?? 200) / 1000 : 0.2
                            DispatchQueue.main.asyncAfter(deadline: .now() + hold) { X68000_Joystick_Set(0, 0) }
                        case "scan":
                            X68000_Key_DownScancode(value)
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { X68000_Key_UpScancode(value) }
                        default:
                            break
                        }
                    }
                    delay += 0.5
                }
            }
        }
        if let name = defaults.string(forKey: "debugBootDisk"),
           let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first {
            let url = documents.appendingPathComponent("MPX68K").appendingPathComponent(name)
            DispatchQueue.main.asyncAfter(deadline: .now() + 3) { [weak self] in
                self?.gameScene?.ejectHDD()
                _ = self?.gameScene?.loadFDDToDrive(url: url, drive: 0)
                if let second = defaults.string(forKey: "debugBootDisk2") {
                    _ = self?.gameScene?.loadFDDToDrive(url: url.deletingLastPathComponent().appendingPathComponent(second), drive: 1)
                }
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) {
                    self?.gameScene?.resetSystem()
                    // The "choose a boot disk" prompt may have come up before the disk went in.
                    if self?.presentedViewController is UIAlertController {
                        self?.dismiss(animated: false)
                    }
                }
            }
        }
    }
    #endif

    // MARK: - Touch input

    private func setUpLayout() {
        let container: UIViewController
        if #available(iOS 27.1, *) {
            // Overlay arrangement: the primary (controls) sits on top of the secondary
            // (screen); when partially folded they move to either side of the fold.
            let arrangement = UIArrangementViewController()
            arrangement.setViewController(controlPanel, for: .primary)
            arrangement.setViewController(screenController, for: .secondary)
            arrangement.updateArrangement(.overlay)
            container = arrangement
        } else {
            container = OverlayContainerViewController(screen: screenController, controls: controlPanel)
        }

        addChild(container)
        container.view.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(container.view)
        NSLayoutConstraint.activate([
            container.view.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            container.view.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            container.view.topAnchor.constraint(equalTo: view.topAnchor),
            container.view.bottomAnchor.constraint(equalTo: view.bottomAnchor),
        ])
        container.didMove(toParent: self)
    }

    // MARK: - Hinge effect

    /// iPhone Duo: switch the "CRT" off while folding shut and back on while opening.
    private func setUpHingeEffect() {
        #if DEBUG && targetEnvironment(simulator)
        // The simulator's Device Hub switches poses without intermediate angles, so
        // preview the CRT effect with a three-finger double tap on the screen. On a device
        // (even a Debug build) the real hinge drives it and these controls stay out.
        let preview = UITapGestureRecognizer(target: self, action: #selector(toggleCRTPreview))
        preview.numberOfTouchesRequired = 3
        preview.numberOfTapsRequired = 2
        screenController.skView.addGestureRecognizer(preview)

        // Device Hub can't produce three-finger taps and keeps Command shortcuts for
        // itself, so also offer a button on the screen's top-leading corner.
        let button = UIButton(type: .system)
        button.setTitle("CRT", for: .normal)
        button.titleLabel?.font = .systemFont(ofSize: 12, weight: .semibold)
        button.tintColor = UIColor.white.withAlphaComponent(0.8)
        button.backgroundColor = UIColor.systemRed.withAlphaComponent(0.35)
        button.layer.cornerRadius = 14
        button.translatesAutoresizingMaskIntoConstraints = false
        button.addTarget(self, action: #selector(toggleCRTPreview), for: .touchUpInside)
        let screenView = screenController.view!
        screenView.addSubview(button)
        NSLayoutConstraint.activate([
            button.widthAnchor.constraint(equalToConstant: 48),
            button.heightAnchor.constraint(equalToConstant: 28),
            button.leadingAnchor.constraint(equalTo: screenView.safeAreaLayoutGuide.leadingAnchor, constant: 16),
            button.topAnchor.constraint(equalTo: screenView.safeAreaLayoutGuide.topAnchor, constant: 16),
        ])

        // Device Hub only switches between fixed poses, so the hinge angle never takes the
        // values in between. This slider stands in for the hinge (CRT effect and throttle).
        let hingeSlider = UISlider()
        hingeSlider.minimumValue = 0
        hingeSlider.maximumValue = 180
        hingeSlider.value = 180
        hingeSlider.minimumTrackTintColor = UIColor.systemRed.withAlphaComponent(0.6)
        hingeSlider.accessibilityLabel = "ヒンジの角度（デバッグ）"
        hingeSlider.addTarget(self, action: #selector(debugHingeSliderChanged(_:)), for: .valueChanged)
        debugHingeLabel.text = "HINGE"
        debugHingeLabel.font = .monospacedDigitSystemFont(ofSize: 12, weight: .semibold)
        debugHingeLabel.textColor = UIColor.white.withAlphaComponent(0.8)
        for subview in [hingeSlider, debugHingeLabel] {
            subview.translatesAutoresizingMaskIntoConstraints = false
            screenView.addSubview(subview)
        }
        NSLayoutConstraint.activate([
            hingeSlider.leadingAnchor.constraint(equalTo: button.trailingAnchor, constant: 12),
            hingeSlider.centerYAnchor.constraint(equalTo: button.centerYAnchor),
            hingeSlider.widthAnchor.constraint(equalToConstant: 160),
            debugHingeLabel.leadingAnchor.constraint(equalTo: hingeSlider.trailingAnchor, constant: 8),
            debugHingeLabel.centerYAnchor.constraint(equalTo: button.centerYAnchor),
        ])
        // Joystick 1's state for diagnosing the CYBER STICK: off (STD), or the number of
        // reports the guest has requested and the throttle sent.
        _ = Timer.scheduledTimer(withTimeInterval: 0.25, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            self.updateDebugHingeLabel()
        }
        #endif
        if #available(iOS 27.1, *) {
            let interaction = UIHingeInteraction { [weak self] _, update in
                self?.hingeChanged(update.hinge)
            }
            view.addInteraction(interaction)
        }
    }

    #if DEBUG && targetEnvironment(simulator)
    /// Command-Shift-P also previews the CRT effect (easier than three fingers in the simulator).
    override var keyCommands: [UIKeyCommand]? {
        [UIKeyCommand(title: "CRT 電源演出", action: #selector(toggleCRTPreview),
                      input: "p", modifierFlags: [.command, .shift])]
    }

    @objc private func toggleCRTPreview() {
        if screenController.isPoweredOn {
            screenController.powerOff()
        } else {
            screenController.powerOn()
        }
    }

    private let debugHingeLabel = UILabel()

    @objc private func debugHingeSliderChanged(_ slider: UISlider) {
        applyHingeAngle(CGFloat(slider.value.rounded()))
        updateDebugHingeLabel()
    }

    private func updateDebugHingeLabel() {
        let angle = hingeDegrees.map { "\(Int($0.rounded()))°" } ?? "--°"
        let joystick: String
        if X68000_Joystick_IsCyberStick(0) != 0 {
            joystick = String(format: "CYB req %u thr $%02X", X68000_Joystick_CyberStickRequests(0), currentThrottle)
        } else {
            joystick = "STD"
        }
        debugHingeLabel.text = "\(angle)  \(joystick)"
    }
    #endif

    /// Angles (degrees) with some hysteresis so the CRT effect doesn't flicker around one angle.
    private static let crtOffAngle: CGFloat = 50
    private static let crtOnAngle: CGFloat = 70

    /// What the hinge angle drives: the CYBER STICK throttle and the CRT power effect.
    private func applyHingeAngle(_ degrees: CGFloat) {
        hingeDegrees = degrees
        updateThrottle()
        if degrees < Self.crtOffAngle {
            screenController.powerOff()
        } else if degrees > Self.crtOnAngle {
            screenController.powerOn()
        }
    }

    @available(iOS 27.1, *)
    private func hingeChanged(_ hinge: UIHinge?) {
        // Folding changes where the panes go; make sure the layout state follows.
        view.setNeedsLayout()
        guard let hinge else {
            // No hinge in this hierarchy (not an iPhone Duo).
            screenController.resetPower()
            hingeDegrees = nil
            updateThrottle(showsHUD: false)
            return
        }
        #if DEBUG
        NSLog("Hinge: %@, %.1f°", String(describing: hinge.status), Double(hinge.angle * 180 / .pi))
        #endif
        switch hinge.status {
        case .partiallyOpen, .fullyOpen:
            applyHingeAngle(hinge.angle * 180 / .pi)
        default:
            // Closed: the app is on the outer display, show the picture as usual.
            screenController.resetPower()
        }
    }

    // MARK: - CYBER STICK

    /// Hinge angles for the CYBER STICK throttle: 80° or less pulls it fully back, 170° or
    /// more pushes it fully forward. Folding further (below 70°) is left to the CRT effect.
    private static let throttleBackAngle: CGFloat = 80
    private static let throttleForwardAngle: CGFloat = 170

    /// Throttle value for the core: 0x00 = pushed fully forward ... 0xFF = pulled fully back.
    static func throttle(forHingeDegrees degrees: CGFloat?, inverted: Bool) -> UInt8 {
        guard let degrees else { return 0x80 }
        let forward = (degrees - throttleBackAngle) / (throttleForwardAngle - throttleBackAngle)
        return UInt8((min(1, max(0, inverted ? forward : 1 - forward)) * 255).rounded())
    }

    private func applyCyberStick() {
        virtualPad.usesCyberStick = usesCyberStick
        X68000_Joystick_SetCyberStick(0, usesCyberStick ? 1 : 0)
        CyberStickSettings.current.applyRapidFire()
        gameScene?.joycontroller?.joystickModeChanged()
        updatePadOutputButton()
        if usesCyberStick {
            updateThrottle(showsHUD: false)
        } else {
            throttleHUD.hide()
        }
    }

    /// Sends the throttle for the current hinge angle (the middle without a hinge).
    /// `showsHUD` is set for hinge movement, which also skips a single step of sensor wobble.
    private func updateThrottle(showsHUD: Bool = true) {
        guard usesCyberStick else { return }
        let value = Self.throttle(forHingeDegrees: hingeDegrees, inverted: CyberStickSettings.current.invertsThrottle)
        if showsHUD, abs(Int(value) - Int(currentThrottle)) == 1, value != 0x00, value != 0xFF {
            return
        }
        let changed = value != currentThrottle
        currentThrottle = value
        X68000_Joystick_SetThrottle(0, value)
        if showsHUD && changed {
            throttleHUD.show(level: CGFloat(255 - Int(value)) / 255)
        }
    }

    private func setUpThrottleHUD() {
        let screenView = screenController.view!
        throttleHUD.translatesAutoresizingMaskIntoConstraints = false
        screenView.addSubview(throttleHUD)
        NSLayoutConstraint.activate([
            throttleHUD.topAnchor.constraint(equalTo: screenView.safeAreaLayoutGuide.topAnchor, constant: 12),
            throttleHUD.trailingAnchor.constraint(equalTo: screenView.safeAreaLayoutGuide.trailingAnchor, constant: -16),
        ])
    }

    // MARK: - RS-232C cross cable

    /// RS-232C: nothing plugged in, or a cross cable to another device running this app.
    /// Not saved: like a real cable, it is plugged in for the session.
    private func rs232cMenu() -> UIMenu {
        let link = RS232CLink.shared
        let unplugged = UIAction(title: "接続しない", image: UIImage(systemName: "xmark.circle"),
                                 state: link.isEnabled ? .off : .on) { _ in
            link.stop()
        }
        let cable = UIAction(title: "対戦ケーブル（クロス接続）",
                             subtitle: "相手側も同じ設定にすると自動でつながります",
                             image: UIImage(systemName: "cable.connector.horizontal"),
                             state: link.isEnabled ? .on : .off) { [weak self] _ in
            self?.startRS232CLink()
        }
        var children: [UIMenuElement] = [UIMenu(options: .displayInline, children: [unplugged, cable])]

        var title = "RS-232C：未接続"
        switch link.state {
        case .off:
            break
        case .searching:
            title = "RS-232C：相手を探しています…"
        case .blocked:
            title = "RS-232C：ローカルネットワークが未許可"
            let settings = UIAction(title: "設定を開く", subtitle: "「ローカルネットワーク」をオンにしてください",
                                    image: UIImage(systemName: "gear")) { _ in
                if let url = URL(string: UIApplication.openSettingsURLString) {
                    UIApplication.shared.open(url)
                }
            }
            children.append(settings)
        case .connected(let peer, _):
            title = "RS-232C：\(peer) と接続中"
            let port = RS232CLink.portSummary()
            let info = UIAction(title: port.settings, subtitle: port.lines,
                                image: UIImage(systemName: port.mismatch ? "exclamationmark.triangle" : "waveform.path"),
                                attributes: .disabled) { _ in }
            children.append(UIMenu(options: .displayInline, children: [info]))
        }
        return UIMenu(title: title, image: UIImage(systemName: "cable.connector.horizontal"), children: children)
    }

    /// While the cable is connected, patch Geograph Seal's handshake as soon as the game has loaded it
    /// (and again whenever it is reloaded), so link play needs no extra step.
    private func patchGeographSealIfLoaded() {
        guard case .connected(_, let isCaller) = RS232CLink.shared.state,
              gameScene?.isEmulatorInitialized == true,
              let loaded = GeographSealLink.loadedVersion(),
              loaded != (isCaller ? .caller : .listener),
              GeographSealLink.prepare(isCaller: isCaller) else { return }
        linkNotice.show("RS-232C：ジオグラフシールの通信対戦に合わせました")
    }

    private func startRS232CLink() {
        let link = RS232CLink.shared
        link.onStateChange = { [weak self] state in
            switch state {
            case .connected(let peer, _):
                self?.linkNotice.show("RS-232C：\(peer) と接続しました")
                self?.geographSealTimer?.invalidate()
                self?.geographSealTimer = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in
                    self?.patchGeographSealIfLoaded()
                }
                return
            case .searching:
                self?.linkNotice.show("RS-232C：接続が切れました。相手を探しています…")
            case .blocked:
                self?.linkNotice.show("RS-232C：設定でローカルネットワークを許可してください")
            case .off:
                break
            }
            self?.geographSealTimer?.invalidate()
            self?.geographSealTimer = nil
        }
        guard !link.isEnabled else { return }
        link.start()
        linkNotice.show("RS-232C：相手を探しています…")
    }

    private func setUpLinkNotice() {
        let screenView = screenController.view!
        linkNotice.translatesAutoresizingMaskIntoConstraints = false
        screenView.addSubview(linkNotice)
        NSLayoutConstraint.activate([
            linkNotice.topAnchor.constraint(equalTo: screenView.safeAreaLayoutGuide.topAnchor, constant: 12),
            linkNotice.centerXAnchor.constraint(equalTo: screenView.centerXAnchor),
            linkNotice.widthAnchor.constraint(lessThanOrEqualTo: screenView.widthAnchor, constant: -32),
        ])
    }

    // MARK: - Main memory

    /// Main memory size Human68k uses: the setting in SRAM ($ED0008), shared with
    /// SWITCH.X. The disk menu is rebuilt each time it opens, so a change made with
    /// SWITCH.X shows here; a new size takes effect at the next reset.
    private func mainMemoryMenu() -> UIMenu? {
        guard let fileSystem = gameScene?.fileSystem else { return nil }
        let current = fileSystem.mainMemorySize
        let installed = fileSystem.installedMemorySize
        let actions = fileSystem.mainMemoryMenuSizes.map { size -> UIAction in
            let label = FileSystem.memorySizeLabel(size)
            let note: String?
            if size > installed {
                note = "搭載している \(FileSystem.memorySizeLabel(installed)) より多い設定です"
            } else if size == installed {
                note = "搭載メモリすべて"
            } else {
                note = nil
            }
            return UIAction(title: label, subtitle: note,
                            state: size == current ? .on : .off) { [weak self] _ in
                guard size != fileSystem.mainMemorySize else { return }
                let saved = fileSystem.setMainMemorySize(size)
                self?.offerResetForMemorySize(label, saved: saved)
            }
        }
        return UIMenu(title: "メインメモリ：\(FileSystem.memorySizeLabel(current))",
                      subtitle: "SWITCH.X の設定と同じ（リセット後に反映）",
                      image: UIImage(systemName: "memorychip"),
                      children: [UIMenu(options: .displayInline, children: actions)])
    }

    private func offerResetForMemorySize(_ label: String, saved: Bool) {
        let message = saved
            ? "リセットすると Human68k が \(label) を使います。SRAM.DAT に保存したので、SWITCH.X でも同じ値が表示されます。"
            : "リセットすると Human68k が \(label) を使いますが、SRAM.DAT に保存できませんでした。アプリを終了すると元のサイズに戻ります。"
        let alert = UIAlertController(title: "メインメモリを \(label) にしました",
                                      message: message,
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "あとで", style: .cancel))
        alert.addAction(UIAlertAction(title: "今すぐリセット", style: .destructive) { [weak self] _ in
            self?.gameScene?.resetSystem()
        })
        present(alert, animated: true)
    }

    /// Joystick port 1: an ordinary 2-button joystick, or a CYBER STICK in analog mode.
    private func joystickMenu() -> UIMenu {
        let standard = UIAction(title: "標準ジョイスティック", subtitle: "2 ボタン",
                                image: UIImage(systemName: "gamecontroller"),
                                state: usesCyberStick ? .off : .on) { [weak self] _ in
            self?.usesCyberStick = false
        }
        let cyber = UIAction(title: "CYBER STICK（アナログ）",
                             subtitle: "連射つき・ヒンジでスロットル操作（80°〜170°）",
                             image: UIImage(systemName: "airplane"),
                             state: usesCyberStick ? .on : .off) { [weak self] _ in
            self?.usesCyberStick = true
        }
        var children: [UIMenuElement] = [UIMenu(options: .displayInline, children: [standard, cyber])]
        if usesCyberStick {
            children.append(cyberStickSettingsMenu())
        }
        let zero2 = UIAction(title: "8BitDo Zero 2（キーボードモード）",
                             subtitle: "R＋START で電源を入れて接続。オンの間は文字キーの一部が使えません",
                             image: UIImage(systemName: "dpad"),
                             state: usesZero2Pad ? .on : .off) { [weak self] _ in
            self?.usesZero2Pad.toggle()
        }
        children.append(UIMenu(options: .displayInline, children: [zero2]))
        return UIMenu(title: usesCyberStick ? "ジョイスティック：CYBER STICK" : "ジョイスティック：標準",
                      image: UIImage(systemName: "gamecontroller"),
                      children: children)
    }

    /// The XE-1AJ's switches (rapid fire for A / B and its speed) and its special modes
    /// (movement multiplier, stick and throttle reversal), plus the touch-only options.
    private func cyberStickSettingsMenu() -> UIMenu {
        let settings = CyberStickSettings.current
        typealias FireMode = CyberStickSettings.FireMode

        func fireMenu(_ name: String, _ keyPath: WritableKeyPath<CyberStickSettings, FireMode>) -> UIMenu {
            let mode = settings[keyPath: keyPath]
            let actions = FireMode.allCases.map { option in
                UIAction(title: option.title, state: option == mode ? .on : .off) { [weak self] _ in
                    self?.changeCyberSettings { $0[keyPath: keyPath] = option }
                }
            }
            return UIMenu(title: "\(name)：\(mode.badge ?? "通常")", children: actions)
        }

        let rates = CyberStickSettings.rapidRates.map { rate in
            UIAction(title: "\(rate) 回/秒", state: rate == settings.rapidRate ? .on : .off) { [weak self] _ in
                self?.changeCyberSettings { $0.rapidRate = rate }
            }
        }

        func gainTitle(_ gain: Float) -> String {
            switch gain {
            case 1: return "標準"
            case 1.5: return "1.5 倍（AP モード）"
            default: return "\(Int(gain)) 倍"
            }
        }
        let gains = CyberStickSettings.stickGains.map { gain in
            UIAction(title: gainTitle(gain), state: gain == settings.stickGain ? .on : .off) { [weak self] _ in
                self?.changeCyberSettings { $0.stickGain = gain }
            }
        }

        let centers = [false, true].map { floating in
            UIAction(title: floating ? "触れた位置" : "固定",
                     subtitle: floating ? "スティックの左側どこからでも操作できる" : nil,
                     state: settings.floatingStick == floating ? .on : .off) { [weak self] _ in
                self?.changeCyberSettings { $0.floatingStick = floating }
            }
        }

        let invertsY = UIAction(title: "スティックの前後を反転",
                                state: settings.invertsStickY ? .on : .off) { [weak self] _ in
            self?.changeCyberSettings { $0.invertsStickY.toggle() }
        }
        let invertsThrottle = UIAction(title: "スロットルの前後を反転",
                                       subtitle: "閉じるほど前",
                                       state: settings.invertsThrottle ? .on : .off) { [weak self] _ in
            self?.changeCyberSettings { $0.invertsThrottle.toggle() }
        }
        let primes = UIAction(title: "A′ / B′ ボタンを表示",
                              subtitle: "XE-1AJ 本体にはないボタン",
                              state: settings.showsPrimeButtons ? .on : .off) { [weak self] _ in
            self?.changeCyberSettings { $0.showsPrimeButtons.toggle() }
        }

        return UIMenu(title: "CYBER STICK の設定", image: UIImage(systemName: "slider.horizontal.3"), children: [
            UIMenu(options: .displayInline, children: [
                fireMenu("A ボタン", \.fireA),
                fireMenu("B ボタン", \.fireB),
                UIMenu(title: "連射の速さ：\(settings.rapidRate) 回/秒", children: rates),
            ]),
            UIMenu(options: .displayInline, children: [
                UIMenu(title: "スティックの移動量：\(gainTitle(settings.stickGain))", children: gains),
                UIMenu(title: "スティックの中心：\(settings.floatingStick ? "触れた位置" : "固定")", children: centers),
                invertsY,
                invertsThrottle,
            ]),
            UIMenu(options: .displayInline, children: [primes]),
        ])
    }

    private func changeCyberSettings(_ change: (inout CyberStickSettings) -> Void) {
        let old = CyberStickSettings.current
        var settings = old
        change(&settings)
        guard settings != old else { return }
        settings.save()
        settings.applyRapidFire()
        virtualPad.cyberSettings = settings
        gameScene?.joycontroller?.cyberSettingsChanged()
        if settings.invertsThrottle != old.invertsThrottle {
            updateThrottle(showsHUD: false)
        }
    }

    private func setUpTouchInput(on skView: SKView) {
        touchMouse = TouchMouseController(view: skView) { [weak self] in self?.gameScene }
        touchMouse?.addSurface(trackpad.touchArea)
        trackpad.onButton = { [weak self] button, pressed in
            self?.touchMouse?.setButton(button, pressed: pressed)
        }

        let panel = controlPanel.view!
        virtualPad.onChange = { [weak self] bits in
            self?.sendPad(bits)
        }
        virtualPad.onCyberChange = { [weak self] input in
            self?.gameScene?.joycontroller?.cyberTouch = input
        }
        virtualPad.onKey = { code, pressed in
            if pressed {
                X68000_Key_Down(code)
            } else {
                X68000_Key_Up(code)
            }
        }
        trackpad.translatesAutoresizingMaskIntoConstraints = false
        panel.addSubview(trackpad)
        // In book posture the analog stick and buttons belong under opposite thumbs.
        // A child of the panel alone cannot receive touches on the screen side.
        view.addSubview(virtualPad)

        fullKeyboard.translatesAutoresizingMaskIntoConstraints = false
        fullKeyboard.onKey = { code, pressed in
            if pressed {
                X68000_Key_DownScancode(UInt32(code))
            } else {
                X68000_Key_UpScancode(UInt32(code))
            }
        }
        panel.addSubview(fullKeyboard)

        soundMonitor.translatesAutoresizingMaskIntoConstraints = false
        soundMonitor.isHidden = true
        soundMonitor.activeModuleProvider = { [weak self] in
            self?.gameScene?.midiOutputController.activeROMModule
        }
        soundMonitor.routeActivityProvider = { [weak self] in
            self?.gameScene?.midiOutputController.activityAtRouteChange
        }
        panel.addSubview(soundMonitor)

        inputModeButton.translatesAutoresizingMaskIntoConstraints = false
        inputModeButton.tintColor = UIColor.white.withAlphaComponent(0.8)
        inputModeButton.backgroundColor = UIColor.white.withAlphaComponent(0.12)
        inputModeButton.layer.cornerRadius = 22
        inputModeButton.addTarget(self, action: #selector(toggleInputMode), for: .touchUpInside)

        padOutputButton.translatesAutoresizingMaskIntoConstraints = false
        padOutputButton.tintColor = UIColor.white.withAlphaComponent(0.8)
        padOutputButton.backgroundColor = UIColor.white.withAlphaComponent(0.12)
        padOutputButton.layer.cornerRadius = 16
        padOutputButton.titleLabel?.font = .systemFont(ofSize: 13, weight: .semibold)
        padOutputButton.addTarget(self, action: #selector(togglePadOutput), for: .touchUpInside)

        keyboardButton.translatesAutoresizingMaskIntoConstraints = false
        keyboardButton.setImage(UIImage(systemName: "keyboard"), for: .normal)
        keyboardButton.tintColor = UIColor.white.withAlphaComponent(0.8)
        keyboardButton.layer.cornerRadius = 22
        keyboardButton.addTarget(self, action: #selector(toggleKeyboard), for: .touchUpInside)
        // On the left: the row on the right already reaches the picture on an iPhone in landscape.
        panel.addSubview(keyboardButton)

        setUpDiskButton()

        innerPanelPicker.translatesAutoresizingMaskIntoConstraints = false
        innerPanelPicker.selection = innerPanel
        innerPanelPicker.onChange = { [weak self] panel in self?.innerPanel = panel }

        // Hidden buttons collapse, so the disk button stays at the right edge on its own
        // while the full keyboard is shown.
        topButtonRow.axis = .horizontal
        topButtonRow.alignment = .center
        topButtonRow.spacing = 8
        [innerPanelPicker, diskButton, padOutputButton, inputModeButton].forEach { topButtonRow.addArrangedSubview($0) }
        topButtonRow.translatesAutoresizingMaskIntoConstraints = false
        panel.addSubview(topButtonRow)

        lampStrip.translatesAutoresizingMaskIntoConstraints = false
        lampStrip.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        panel.addSubview(lampStrip)

        driveBay.translatesAutoresizingMaskIntoConstraints = false
        driveBay.menuProvider = { [weak self] drive in
            guard let self else { return [] }
            switch drive {
            case .floppy(let number): return self.floppyMenu(for: number).children
            case .hardDisk: return self.hardDiskMenu().children
            }
        }
        driveBay.onEject = { [weak self] drive in
            switch drive {
            case .floppy(let number): self?.gameScene?.ejectFDDFromDrive(number)
            case .hardDisk: self?.gameScene?.ejectHDD()
            }
        }
        driveBay.activeModuleProvider = { [weak self] in
            self?.gameScene?.midiOutputController.activeROMModule
        }
        driveBay.routeActivityProvider = { [weak self] in
            self?.gameScene?.midiOutputController.activityAtRouteChange
        }
        driveBay.moduleMenuProvider = { [weak self] in
            self?.midiMenu()?.children ?? []
        }
        panel.addSubview(driveBay)

        panel.addLayoutGuide(controlArea)
        let guide = controlArea
        let safe = panel.safeAreaLayoutGuide
        controlAreaTopToPanel = controlArea.topAnchor.constraint(equalTo: safe.topAnchor)
        controlAreaTopToScreen = controlArea.topAnchor.constraint(equalTo: skView.bottomAnchor, constant: 4)
        controlAreaTopToPanel?.isActive = true
        panel.addLayoutGuide(surfaceArea)
        surfaceTopToButtons = surfaceArea.topAnchor.constraint(equalTo: topButtonRow.bottomAnchor)
        surfaceTopToDriveBay = surfaceArea.topAnchor.constraint(equalTo: driveBay.bottomAnchor, constant: 4)
        surfaceTopToButtons?.isActive = true
        keyboardTopToSurface = fullKeyboard.topAnchor.constraint(equalTo: surfaceArea.topAnchor, constant: 6)
        keyboardLowerHalf = fullKeyboard.heightAnchor.constraint(equalTo: guide.heightAnchor,
                                                                 multiplier: ScreenViewController.keyboardHeight)
        keyboardTopToSurface?.isActive = true
        NSLayoutConstraint.activate([
            controlArea.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
            controlArea.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
            controlArea.bottomAnchor.constraint(equalTo: safe.bottomAnchor),

            fullKeyboard.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 6),
            fullKeyboard.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -6),
            fullKeyboard.bottomAnchor.constraint(equalTo: guide.bottomAnchor, constant: -8),

            trackpad.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 16),
            trackpad.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -16),
            trackpad.topAnchor.constraint(equalTo: surfaceArea.topAnchor, constant: 12),
            trackpad.bottomAnchor.constraint(equalTo: guide.bottomAnchor, constant: -16),

            soundMonitor.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 8),
            soundMonitor.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -8),
            soundMonitor.topAnchor.constraint(equalTo: surfaceArea.topAnchor, constant: 6),
            soundMonitor.bottomAnchor.constraint(equalTo: guide.bottomAnchor, constant: -8),

            topButtonRow.topAnchor.constraint(equalTo: guide.topAnchor, constant: 8),
            topButtonRow.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -12),
            topButtonRow.heightAnchor.constraint(equalToConstant: 44),

            surfaceArea.leadingAnchor.constraint(equalTo: guide.leadingAnchor),
            surfaceArea.trailingAnchor.constraint(equalTo: guide.trailingAnchor),
            surfaceArea.bottomAnchor.constraint(equalTo: guide.bottomAnchor),

            lampStrip.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 16),
            lampStrip.centerYAnchor.constraint(equalTo: topButtonRow.centerYAnchor),
            lampStrip.trailingAnchor.constraint(lessThanOrEqualTo: topButtonRow.leadingAnchor, constant: -12),

            driveBay.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 12),
            driveBay.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -12),
            driveBay.topAnchor.constraint(equalTo: topButtonRow.bottomAnchor, constant: 8),

            keyboardButton.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 12),
            keyboardButton.centerYAnchor.constraint(equalTo: topButtonRow.centerYAnchor),
            keyboardButton.widthAnchor.constraint(equalToConstant: 44),
            keyboardButton.heightAnchor.constraint(equalToConstant: 44),

            innerPanelPicker.widthAnchor.constraint(equalToConstant: 176),
            innerPanelPicker.heightAnchor.constraint(equalToConstant: 32),

            inputModeButton.widthAnchor.constraint(equalToConstant: 44),
            inputModeButton.heightAnchor.constraint(equalToConstant: 44),
            diskButton.widthAnchor.constraint(equalToConstant: 44),
            diskButton.heightAnchor.constraint(equalToConstant: 44),
            padOutputButton.widthAnchor.constraint(equalToConstant: 56),
            padOutputButton.heightAnchor.constraint(equalToConstant: 32),
        ])

        inputMode = UserDefaults.standard.bool(forKey: Self.virtualPadDefaultsKey) ? .pad : .mouse
    }

    // MARK: - Disk menu

    private static let recentDisksDefaultsKey = "ios_recent_disks"
    private static let maxRecentDisks = 8

    private func setUpDiskButton() {
        diskButton.setImage(UIImage(systemName: "opticaldiscdrive"), for: .normal)
        diskButton.tintColor = UIColor.white.withAlphaComponent(0.8)
        diskButton.backgroundColor = UIColor.white.withAlphaComponent(0.12)
        diskButton.layer.cornerRadius = 22
        diskButton.accessibilityLabel = "ディスク"
        diskButton.showsMenuAsPrimaryAction = true
        // Keep drive 0 above drive 1 even when the menu opens upward (button low on screen).
        diskButton.preferredMenuElementOrder = .fixed
        // Rebuilt each time it opens so the drive contents are current.
        diskButton.menu = UIMenu(children: [
            UIDeferredMenuElement.uncached { [weak self] completion in
                completion(self?.diskMenuElements() ?? [])
            }
        ])
    }

    private func diskMenuElements() -> [UIMenuElement] {
        var elements: [UIMenuElement] = (0..<2).map(floppyMenu(for:))
        elements.append(hardDiskMenu())
        if let midi = midiMenu() { elements.append(midi) }
        if let speed = speedMenu() { elements.append(speed) }
        if let memory = mainMemoryMenu() { elements.append(memory) }
        elements.append(joystickMenu())
        elements.append(rs232cMenu())
        let reset = UIAction(title: "リセット", image: UIImage(systemName: "arrow.counterclockwise")) { [weak self] _ in
            self?.gameScene?.resetSystem()
        }
        elements.append(UIMenu(options: .displayInline, children: [reset]))
        return elements
    }

    /// MIDI output: internal SC-55 or MT-32 (from their ROMs in Documents/MPX68K, or a
    /// SoundFont for a module without ROMs) or external CoreMIDI.
    private func midiMenu() -> UIMenu? {
        guard let midi = gameScene?.midiOutputController else { return nil }
        let active = midi.activeInternalSynth
        let substituted = midi.substituteSoundFont != nil
        let soundFont = SoundFontLibrary.installed()
        let downloading = SoundFontDownload.shared.progress

        func internalAction(_ kind: MIDIController.InternalSynth) -> UIAction {
            let hasROMs = MIDIController.hasROMsInLibrary(for: kind)
            let subtitle: String?
            if active == kind, substituted {
                subtitle = "SoundFont で代用中"
            } else if hasROMs {
                subtitle = nil
            } else if soundFont != nil {
                subtitle = "ROM がないため SoundFont で代用"
            } else if downloading != nil {
                subtitle = "ROM なし・SoundFont を取得中"
            } else {
                subtitle = "ROM なし・SoundFont で代用できます"
            }
            return UIAction(title: "内蔵 \(kind.displayName)",
                            subtitle: subtitle,
                            image: UIImage(systemName: kind == .sc55 ? "pianokeys" : "pianokeys.inverse"),
                            state: active == kind ? .on : .off) { [weak self] _ in
                guard hasROMs || soundFont != nil else {
                    self?.offerSoundFontDownload(for: kind)
                    return
                }
                // A choice made now wins over the one waiting for the download.
                MIDIController.pendingSoundFontChoice = nil
                self?.selectInternalSynth(kind)
            }
        }
        let useSC55 = internalAction(.sc55)
        let useMT32 = internalAction(.mt32)
        let useExternal = UIAction(title: "外部 MIDI",
                                   image: UIImage(systemName: "cable.connector"),
                                   state: active == nil ? .on : .off) { _ in
            MIDIController.pendingSoundFontChoice = nil
            midi.iOSMIDIOutput = .external
            midi.applyIOSMIDIOutput()
        }
        var children: [UIMenuElement] = [UIMenu(options: .displayInline, children: [useSC55, useMT32, useExternal])]
        if let downloading {
            children.append(UIAction(title: "SoundFont の取得を中止",
                                     subtitle: "\(Int(downloading * Double(SoundFontDownload.size) / 1_000_000)) / 216 MB 取得済み（次回は続きから）",
                                     image: UIImage(systemName: "xmark.circle")) { _ in
                MIDIController.pendingSoundFontChoice = nil
                SoundFontDownload.shared.cancel()
            })
        }

        if let kind = active, let synth = midi.activeSynthesizer {
            let current = Int((synth.volume * 100).rounded())
            let levels = [25, 50, 75, 100]
            let volume = UIMenu(title: "\(kind.displayName) 音量", image: UIImage(systemName: "speaker.wave.2"),
                                children: levels.map { level in
                UIAction(title: "\(level)%", state: current == level ? .on : .off) { _ in
                    synth.volume = Double(level) / 100
                }
            })
            children.append(volume)
            // A C major chord at full velocity, 1.5 s (a single note is quite quiet).
            let test = UIAction(title: "\(kind.displayName) テスト音", image: UIImage(systemName: "play.circle")) { _ in
                midi.playInternalTestChord()
            }
            children.append(test)
        }
        var title = "MIDI：外部 MIDI"
        if let kind = active {
            title = "MIDI：内蔵 \(kind.displayName)" + (substituted ? "（SoundFont で代用）" : "")
        }
        let menu = UIMenu(title: title, image: UIImage(systemName: "music.note"), children: children)
        if let file = midi.substituteSoundFont {
            menu.subtitle = file.lastPathComponent
        } else if active == .mt32, let rom = MT32Synthesizer.shared.loadedROMDescription {
            menu.subtitle = rom
        }
        return menu
    }

    /// CPU clock (saved, same as the macOS Clock menu) and emulation speed (Turbo / No-Wait, this session only).
    private func speedMenu() -> UIMenu? {
        guard let scene = gameScene else { return nil }
        let clock = Int(UserDefaults.standard.string(forKey: "clock") ?? "") ?? 24
        let speed = scene.emulationSpeed

        let clocks: [(String, Int)] = [
            ("1 MHz", 1), ("10 MHz", 10), ("16 MHz", 16), ("24 MHz（標準）", 24),
            ("40 MHz", 40), ("50 MHz（最大）", 50),
        ]
        let clockActions = clocks.map { title, mhz in
            UIAction(title: title, state: clock == mhz ? .on : .off) { [weak scene] _ in
                scene?.setCPUClock(mhz)
            }
        }
        let speeds: [(String, Int)] = [
            ("等速", 1), ("ターボ 2倍", 2), ("ターボ 3倍", 3),
            ("ターボ 4倍", 4), ("ターボ 5倍", 5), ("ノーウェイト", 0),
        ]
        let speedActions = speeds.map { title, value in
            UIAction(title: title, state: speed == value ? .on : .off) { [weak scene] _ in
                scene?.setEmulationSpeed(value)
            }
        }

        let speedTitle = speeds.first { $0.1 == speed }?.0 ?? "等速"
        return UIMenu(title: "速度：\(clock) MHz・\(speedTitle)", image: UIImage(systemName: "speedometer"), children: [
            UIMenu(title: "CPU クロック", options: .displayInline, children: clockActions),
            UIMenu(title: "エミュレーション速度", options: .displayInline, children: speedActions),
        ])
    }

    private func selectInternalSynth(_ kind: MIDIController.InternalSynth) {
        guard let midi = gameScene?.midiOutputController else { return }
        midi.iOSMIDIOutput = kind == .sc55 ? .sc55 : .mt32
        midi.applyIOSMIDIOutput { [weak self] result in
            // Only an explicit choice reports a problem; startup falls back silently.
            switch result {
            case .rom, .soundFont(romsUnusable: false): break
            case .soundFont(romsUnusable: true): self?.showROMsReplacedBySoundFont(kind)
            case .external: self?.showInternalSynthUnavailable(kind)
            }
        }
    }

    // MARK: - SoundFont in place of missing SC-55 / MT-32 ROMs

    private func offerSoundFontDownload(for kind: MIDIController.InternalSynth) {
        if SoundFontDownload.shared.progress != nil {
            MIDIController.pendingSoundFontChoice = kind // The last choice counts.
            showNotice(title: "SoundFont を取得中です", message: "終わると、内蔵 \(kind.displayName) に切り替わります。")
            return
        }
        let alert = UIAlertController(
            title: "\(kind.displayName) を SoundFont で代用",
            message: "\(kind.displayName) の ROM がなくても、SoundFont で鳴らせます。フリーの MuseScore_General（MIT ライセンス）を配布サイト（ftp.osuosl.org）から取得します。\n"
                + "サイズは約 216 MB です。Wi-Fi での取得をおすすめします。回線によっては長くかかりますが、取得中も操作を続けられます。\n"
                + "音色は実機と異なります。後から ROM を置けば ROM で鳴ります。",
            preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "ダウンロード", style: .default) { [weak self] _ in
            do {
                MIDIController.pendingSoundFontChoice = kind
                try SoundFontDownload.shared.start()
            } catch {
                MIDIController.pendingSoundFontChoice = nil
                self?.showNotice(title: "SoundFont を取得できません", message: error.localizedDescription)
            }
        })
        alert.addAction(UIAlertAction(title: "キャンセル", style: .cancel))
        present(alert, animated: true)
    }

    private func soundFontDownloadFinished(_ result: Result<Bool, Error>) {
        switch result {
        case .success(false):
            break // The user chose another output meanwhile: restarting it would cut its sound.
        case .success(true):
            gameScene?.midiOutputController.applyIOSMIDIOutput { [weak self] _ in
                guard let midi = self?.gameScene?.midiOutputController, midi.substituteSoundFont != nil,
                      let kind = midi.activeInternalSynth else { return }
                self?.showNotice(title: "SoundFont を取得しました", message: "内蔵 \(kind.displayName) を SoundFont で代用します。")
            }
        case .failure(let error):
            MIDIController.pendingSoundFontChoice = nil
            showNotice(title: "SoundFont を取得できませんでした",
                       message: error.localizedDescription + "\nMIDI メニューからやり直せます。途中まで取得できていれば続きから始めます。")
        }
    }

    private func showROMsReplacedBySoundFont(_ kind: MIDIController.InternalSynth) {
        showNotice(title: "\(kind.displayName) の ROM を使えません",
                   message: "MPX68K フォルダの \(kind.displayName) の ROM を読み込めなかったため、SoundFont で代用します。ROM がそろっているか確認してください。")
    }

    /// Waits while something else is presented, such as the alert whose button led here.
    private func showNotice(title: String, message: String) {
        guard presentedViewController == nil else {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { [weak self] in
                self?.showNotice(title: title, message: message)
            }
            return
        }
        let alert = UIAlertController(title: title, message: message, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "OK", style: .default))
        present(alert, animated: true)
    }

    private func showInternalSynthUnavailable(_ kind: MIDIController.InternalSynth) {
        let message: String
        switch kind {
        case .sc55:
            message = "MPX68K フォルダの SC-55 ROM を読み込めなかったため、外部 MIDI に出力します。\n"
                + "初代 SC-55 の sc55_rom1.bin、sc55_rom2.bin、sc55_waverom1.bin〜sc55_waverom3.bin が必要です（mkII は非対応）。"
        case .mt32:
            message = "MPX68K フォルダの MT-32 ROM を読み込めなかったため、外部 MIDI に出力します。\n"
                + "MT-32（または CM-32L）のコントロール ROM と PCM ROM が必要です。ファイル名は問いません"
                + "（例: MT32_CONTROL.ROM と MT32_PCM.ROM）。分割されたダンプは非対応です。"
        }
        let alert = UIAlertController(title: "内蔵 \(kind.displayName) を使えません",
                                      message: message, preferredStyle: .alert)
        if SoundFontLibrary.installed() == nil {
            alert.addAction(UIAlertAction(title: "SoundFont で代用…", style: .default) { [weak self] _ in
                self?.offerSoundFontDownload(for: kind)
            })
        }
        alert.addAction(UIAlertAction(title: "OK", style: .default))
        present(alert, animated: true)
    }

    private func floppyMenu(for drive: Int) -> UIMenu {
        let mounted = mountedFloppyURL(drive)
        let insert = UIAction(title: mounted == nil ? "ディスクを入れる…" : "ディスクを入れ替える…",
                              image: UIImage(systemName: "square.and.arrow.down")) { [weak self] _ in
            self?.presentDiskLibrary(kind: .floppy, drive: drive)
        }
        let eject = UIAction(title: "取り出す", image: UIImage(systemName: "eject"),
                             attributes: mounted == nil ? .disabled : .destructive) { [weak self] _ in
            self?.gameScene?.ejectFDDFromDrive(drive)
        }
        var children: [UIMenuElement] = [insert, eject]
        let recent = recentDisks().filter { $0.standardizedFileURL != mounted?.standardizedFileURL }
        if !recent.isEmpty {
            children.append(UIMenu(title: "最近使ったディスク", image: UIImage(systemName: "clock"),
                                   children: recent.map { url in
                UIAction(title: url.lastPathComponent) { [weak self] _ in
                    self?.insertFloppy(url, drive: drive)
                }
            }))
        }
        return UIMenu(title: "ドライブ\(drive)：\(mounted?.lastPathComponent ?? "（なし）")",
                      image: UIImage(systemName: "square.fill"), children: children)
    }

    private func hardDiskMenu() -> UIMenu {
        let mounted = mountedHardDiskURL()
        let attach = UIAction(title: mounted == nil ? "接続…" : "入れ替える…",
                              image: UIImage(systemName: "externaldrive.badge.plus")) { [weak self] _ in
            self?.presentDiskLibrary(kind: .hardDisk, drive: 0)
        }
        let detach = UIAction(title: "取り外す", image: UIImage(systemName: "eject"),
                              attributes: mounted == nil ? .disabled : .destructive) { [weak self] _ in
            self?.gameScene?.ejectHDD()
        }
        return UIMenu(title: "HDD：\(mounted?.lastPathComponent ?? "（なし）")",
                      image: UIImage(systemName: "externaldrive"), children: [attach, detach])
    }

    private func mountedFloppyURL(_ drive: Int) -> URL? {
        guard X68000_IsFDDReady(drive) != 0, let path = X68000_GetFDDFilename(drive) else { return nil }
        let string = String(cString: path)
        return string.isEmpty ? nil : URL(fileURLWithPath: string)
    }

    private func mountedHardDiskURL() -> URL? {
        guard X68000_IsHDDReady() != 0, let path = X68000_GetHDDFilename() else { return nil }
        let string = String(cString: path)
        return string.isEmpty ? nil : URL(fileURLWithPath: string)
    }

    /// `boots` starts the machine from the disk, for the prompt for a boot disk.
    private func presentDiskLibrary(kind: DiskLibraryViewController.Kind, drive: Int, boots: Bool = false) {
        let title = kind == .floppy ? "ドライブ\(drive)に入れるディスク" : "接続するハードディスク"
        let mounted = kind == .floppy ? mountedFloppyURL(drive) : mountedHardDiskURL()
        let library = DiskLibraryViewController(
            title: title, kind: kind, mountedURL: mounted,
            onSelect: { [weak self] url in self?.mount(url, kind: kind, drive: drive, boots: boots) },
            onImport: { [weak self] in
                if boots {
                    self?.presentDiskPicker()
                } else {
                    self?.importDisks(kind: kind, drive: drive)
                }
            })
        let navigation = UINavigationController(rootViewController: library)
        if let sheet = navigation.sheetPresentationController {
            sheet.detents = [.medium(), .large()]
            sheet.prefersGrabberVisible = true
        }
        present(navigation, animated: true)
    }

    /// Imports disk images from elsewhere into the library and mounts the first one.
    private func importDisks(kind: DiskLibraryViewController.Kind, drive: Int) {
        presentDocumentPicker(contentTypes: Self.diskContentTypes, allowsMultipleSelection: true) { [weak self] urls in
            guard let self, let urls, !urls.isEmpty else { return }
            let imported = urls.map(self.importIntoDocuments)
            if let first = imported.first(where: { kind.extensions.contains($0.pathExtension.lowercased()) }) {
                self.mount(first, kind: kind, drive: drive)
            }
        }
    }

    /// `boots` resets the machine once the disk is in. Only the prompt for a boot disk passes true.
    private func mount(_ url: URL, kind: DiskLibraryViewController.Kind, drive: Int, boots: Bool = false) {
        switch kind {
        case .floppy:
            insertFloppy(url, drive: drive, boots: boots)
        case .hardDisk:
            gameScene?.loadHDD(url: url) { [weak self] result in
                guard let self else { return }
                switch result {
                case .success:
                    self.awaitsFirstBootDisk = false
                    self.rememberRecentDisk(url)
                    if boots { self.gameScene?.resetSystem() }
                case .failure(let error):
                    self.showDiskError(error, name: url.lastPathComponent)
                }
            }
        }
    }

    private func insertFloppy(_ url: URL, drive: Int, boots: Bool = false) {
        switch gameScene?.loadFDDToDrive(url: url, drive: drive) {
        case .success:
            awaitsFirstBootDisk = false
            rememberRecentDisk(url)
            if boots {
                // Same as a first boot disk from Files: boot from it.
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { [weak self] in
                    self?.gameScene?.resetSystem()
                }
            }
        case .failure(let error):
            showDiskError(error, name: url.lastPathComponent)
        case nil:
            break
        }
    }

    private func showDiskError(_ error: Error, name: String) {
        let alert = UIAlertController(title: "\(name) を読み込めませんでした",
                                      message: error.localizedDescription, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "OK", style: .default))
        present(alert, animated: true)
    }

    /// Recently used disks, stored by file name inside Documents/MPX68K.
    private func recentDisks() -> [URL] {
        guard let folder = DiskLibraryViewController.libraryFolder else { return [] }
        let names = UserDefaults.standard.stringArray(forKey: Self.recentDisksDefaultsKey) ?? []
        return names
            .map { folder.appendingPathComponent($0) }
            .filter { DiskLibraryViewController.Kind.floppy.extensions.contains($0.pathExtension.lowercased())
                && FileManager.default.fileExists(atPath: $0.path) }
    }

    private func rememberRecentDisk(_ url: URL) {
        let name = url.lastPathComponent
        var names = UserDefaults.standard.stringArray(forKey: Self.recentDisksDefaultsKey) ?? []
        names.removeAll { $0 == name }
        names.insert(name, at: 0)
        UserDefaults.standard.set(Array(names.prefix(Self.maxRecentDisks)), forKey: Self.recentDisksDefaultsKey)
    }

    // MARK: Virtual pad output

    @objc private func togglePadOutput() {
        virtualPad.releaseAll()
        padUsesCursorKeys.toggle()
        UserDefaults.standard.set(padUsesCursorKeys, forKey: Self.padCursorKeysDefaultsKey)
        updatePadOutputButton()
    }

    // UIArrangementViewController can detach a pane during setup or folding.
    // Convert the laid-out surface instead of constraining across its view hierarchy.
    // The pad lives outside the panel, so it must not outlive the panel's surface:
    // while the panel is detached the pad is invisible, takes no touches and holds nothing.
    private func layoutVirtualPad() {
        guard !virtualPad.isHidden else { return }
        guard let panel = controlPanel.viewIfLoaded, panel.window != nil, !panel.isHidden,
              surfaceArea.owningView != nil else {
            if virtualPad.isUserInteractionEnabled {
                virtualPad.releaseAll()
                virtualPad.isUserInteractionEnabled = false
                virtualPad.alpha = 0
            }
            return
        }
        if !virtualPad.isUserInteractionEnabled {
            virtualPad.isUserInteractionEnabled = true
            virtualPad.alpha = 1
        }
        var frame = panel.convert(surfaceArea.layoutFrame, to: view)
        if isBookPosture && usesCyberStick && !padUsesCursorKeys {
            let safe = view.safeAreaLayoutGuide.layoutFrame
            let screen = screenController.view.convert(screenController.view.bounds, to: view)
            let leftEdge = min(screen.maxX, frame.maxX) - safe.minX
            let rightEdge = max(screen.minX, frame.minX) - safe.minX
            virtualPad.fold = min(leftEdge, rightEdge)...max(leftEdge, rightEdge)
            frame.origin.x = safe.minX
            frame.size.width = safe.width
        } else {
            virtualPad.fold = nil
        }
        if virtualPad.frame != frame { virtualPad.frame = frame }
    }

    private func updatePadOutputButton() {
        // Keep the picture above the left thumb when the stick shares the screen pane.
        let spansBothSides = isBookPosture && usesCyberStick && !padUsesCursorKeys && !virtualPad.isHidden
        screenController.alignsToTop = stacksControlsBelowScreen || spansBothSides || keyboardSharesScreenPane
        layoutVirtualPad()
        virtualPad.usesKeys = padUsesCursorKeys
        padOutputButton.setTitle(padUsesCursorKeys ? "KEY" : (usesCyberStick ? "CYB" : "JOY"), for: .normal)
        padOutputButton.accessibilityLabel = padUsesCursorKeys
            ? "方向パッド: カーソルキー（タップでジョイスティックに切り替え）"
            : "方向パッド: ジョイスティック（タップでカーソルキーに切り替え）"
    }

    /// Sends the pad state as joystick bits, or the directions as cursor keys.
    private func sendPad(_ bits: UInt8) {
        let directions: [(bit: UInt8, key: UInt32)] = [
            (JOY_UP, 0x111), (JOY_DOWN, 0x112), (JOY_RIGHT, 0x113), (JOY_LEFT, 0x114),
        ]
        let directionMask: UInt8 = JOY_UP | JOY_DOWN | JOY_LEFT | JOY_RIGHT
        if padUsesCursorKeys {
            let changed = (bits ^ lastPadBits) & directionMask
            for (bit, key) in directions where changed & bit != 0 {
                if bits & bit != 0 {
                    X68000_Key_Down(key)
                } else {
                    X68000_Key_Up(key)
                }
            }
        }
        gameScene?.joycontroller?.digitalTouch = padUsesCursorKeys ? bits & ~directionMask : bits
        lastPadBits = bits
    }

    /// The keyboard is up with neither the fold nor free space below the screen to put it on.
    private var keyboardSharesScreenPane: Bool {
        !fullKeyboard.isHidden && !isSplit && !stacksControlsBelowScreen
    }

    @objc private func toggleKeyboard() {
        showsKeyboard.toggle()
    }

    @objc private func toggleInputMode() {
        inputMode = (inputMode == .mouse) ? .pad : .mouse
        UserDefaults.standard.set(inputMode == .pad, forKey: Self.virtualPadDefaultsKey)
    }

    private func applyInputMode() {
        // Upright inner display: the picker chooses the lower part. Elsewhere the round
        // buttons switch between the pad and the (touch) mouse, and bring up the keyboard.
        let surface: InnerPanel
        if isUprightInnerDisplay {
            surface = innerPanel
        } else if showsKeyboard {
            surface = .keyboard
        } else {
            surface = inputMode == .pad ? .pad : .trackpad
        }
        innerPanelPicker.setHiddenInStackView(!isUprightInnerDisplay)
        innerPanelPicker.selection = innerPanel
        inputModeButton.setHiddenInStackView(isUprightInnerDisplay || surface == .keyboard)
        keyboardButton.isHidden = isUprightInnerDisplay
        keyboardButton.backgroundColor = UIColor.white.withAlphaComponent(surface == .keyboard ? 0.35 : 0.12)
        keyboardButton.accessibilityLabel = surface == .keyboard ? "キーボードを隠す" : "キーボードを表示"

        // The lamps sit at the top edge of the "keyboard"; the book posture has the drive bay instead.
        lampStrip.isHidden = !isUprightInnerDisplay
        lampStrip.showsKeyboardLEDs = surface == .keyboard
        driveBay.isHidden = !isBookPosture
        // Deactivate before activating so the two never conflict.
        let surfaceTop = isBookPosture ? surfaceTopToDriveBay : surfaceTopToButtons
        let unusedSurfaceTop = isBookPosture ? surfaceTopToButtons : surfaceTopToDriveBay
        unusedSurfaceTop?.isActive = false
        surfaceTop?.isActive = true

        fullKeyboard.isHidden = surface != .keyboard
        if surface != .keyboard {
            fullKeyboard.releaseAll()
        }
        // Deactivate before activating, as above.
        let sharesPane = keyboardSharesScreenPane
        (sharesPane ? keyboardTopToSurface : keyboardLowerHalf)?.isActive = false
        (sharesPane ? keyboardLowerHalf : keyboardTopToSurface)?.isActive = true
        screenController.leavesRoomForKeyboard = sharesPane

        // The screen stays a touch mouse unless the pad is shown.
        let isPad = surface == .pad
        touchMouse?.isEnabled = !isPad
        virtualPad.isHidden = !isPad
        padOutputButton.setHiddenInStackView(!isPad)
        updatePadOutputButton()
        if !isPad {
            virtualPad.releaseAll()
        }
        // The mouse buttons belong to the dedicated trackpad, never the screen overlay.
        let hasTrackpadRoom = isSplit || (isUprightInnerDisplay && stacksControlsBelowScreen)
        let showTrackpad = surface == .trackpad && hasTrackpadRoom
        if !isPad && !trackpad.isHidden && !showTrackpad {
            touchMouse?.cancelInput()
        }
        trackpad.isHidden = !showTrackpad
        soundMonitor.isHidden = surface != .sound
        // ボタンには「切り替え先」を表示する
        let symbol = isPad ? "cursorarrow" : "gamecontroller"
        inputModeButton.setImage(UIImage(systemName: symbol), for: .normal)
        inputModeButton.accessibilityLabel = isPad ? "マウス操作に切り替え" : "仮想パッドに切り替え"
    }

    // MARK: - Disk images

    func load(_ url: URL) {
        if awaitsFirstBootDisk, !Self.hasBootMedia() {
            resetWhenBootMediaReady = true
        }
        gameScene?.load(url: url)
    }

    private static func hasBootMedia() -> Bool {
        X68000_IsFDDReady(0) != 0 || X68000_IsFDDReady(1) != 0 || X68000_IsHDDReady() != 0
    }

    @objc private func diskImageLoadFinished(_ notification: Notification) {
        let url = notification.object as? URL
        // 読み込み完了はバックグラウンドから通知されることがある
        DispatchQueue.main.async { [weak self] in
            if let url, DiskLibraryViewController.Kind.floppy.extensions.contains(url.pathExtension.lowercased()) {
                self?.rememberRecentDisk(url)
            }
            self?.handleDiskImageLoadFinished(attempt: 0)
        }
    }

    /// 完了通知の時点ではドライブへの挿入がまだ終わっていないことがあるため、少し待って確認する。
    private func handleDiskImageLoadFinished(attempt: Int) {
        guard Self.hasBootMedia() else {
            if attempt < 20 {
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { [weak self] in
                    self?.handleDiskImageLoadFinished(attempt: attempt + 1)
                }
            } else {
                // Nothing went in: don't leave the reset armed for a later disk change.
                resetWhenBootMediaReady = false
            }
            return
        }
        awaitsFirstBootDisk = false
        DiskStateManager.shared.saveCurrentState()
        if let alert = bootMediaAlert, alert.presentingViewController != nil {
            alert.dismiss(animated: true)
        }
        if resetWhenBootMediaReady {
            resetWhenBootMediaReady = false
            // macOS 版の resetAfterBootMediaInsert と同じく、読み込みが落ち着いてからリセットする
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { [weak self] in
                self?.gameScene?.resetSystem()
            }
        }
    }

    /// 起動時の自動マウント後に FileSystem から呼ばれる。起動メディアが無ければ選択を促す。
    func promptForBootMediaIfNeeded() {
        promptForBootMediaIfNeeded(attempt: 0)
    }

    /// 復元したディスクはドライブへの挿入が少し遅れるので、しばらく待ってから判断する。
    private func promptForBootMediaIfNeeded(attempt: Int) {
        if Self.hasBootMedia(), !resetWhenBootMediaReady { awaitsFirstBootDisk = false }
        guard !didPromptForBootMedia, !Self.hasBootMedia(), presentedViewController == nil else { return }
        if attempt < 6 {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { [weak self] in
                self?.promptForBootMediaIfNeeded(attempt: attempt + 1)
            }
            return
        }
        didPromptForBootMedia = true

        let alert = UIAlertController(
            title: "起動ディスクを選択してください",
            message: "ディスクイメージ（.xdf / .dim / .d88 / .hdf など）を選ぶと起動します。",
            preferredStyle: .alert)
        if !DiskLibraryViewController.diskImages(of: .floppy).isEmpty {
            alert.addAction(UIAlertAction(title: "ディスク一覧から選択…", style: .default) { [weak self] _ in
                self?.presentDiskLibrary(kind: .floppy, drive: 0, boots: true)
            })
        }
        alert.addAction(UIAlertAction(title: "ファイルを選択…", style: .default) { [weak self] _ in
            self?.presentDiskPicker()
        })
        alert.addAction(UIAlertAction(title: "キャンセル", style: .cancel) { [weak self] _ in
            self?.awaitsFirstBootDisk = false
        })
        bootMediaAlert = alert
        present(alert, animated: true)
    }

    private func presentDiskPicker() {
        presentDocumentPicker(contentTypes: Self.diskContentTypes, allowsMultipleSelection: false) { [weak self] urls in
            guard let self, let url = urls?.first else { return }
            // Mount like the disk menu does. load(_:) goes through FileSystem's security-scoped
            // loader, which gives up on a file already inside our own Documents folder.
            let imported = self.importIntoDocuments(url)
            let ext = imported.pathExtension.lowercased()
            let kind: DiskLibraryViewController.Kind =
                DiskLibraryViewController.Kind.hardDisk.extensions.contains(ext) ? .hardDisk : .floppy
            self.mount(imported, kind: kind, drive: 0, boots: true)
        }
    }

    // MARK: - ROM files

    /// FileSystem / GameScene から呼ばれる（macOS 版と同じ名前）。足りない ROM を選んでもらい、
    /// Documents/MPX68K に取り込めたら completion(true)。
    func promptForMissingROMFiles(_ missing: [String], completion: @escaping (Bool) -> Void) {
        guard !missing.isEmpty else {
            completion(true)
            return
        }
        // エミュレータ初期化は画面表示より先に走るため、表示できるまで待つ
        guard view.window != nil else {
            pendingPresentations.append { [weak self] in
                self?.promptForMissingROMFiles(missing, completion: completion)
            }
            return
        }

        let names = missing.joined(separator: " と ")
        var message = "\(names) を選択してください。"
        if missing.contains("CGROM.DAT") {
            message += "\nCGROM.DAT が無いときは、選ばずに進めると端末のフォントから文字を作って起動します。あとから CGROM.DAT を置けばそちらを使います。"
        }
        if missing.contains("IPLROM.DAT") {
            message += "\nIPLROM.DAT が無いときは、シャープが無償公開した IPL-ROM を配布サイトから取得できます。"
        }
        message += "\nXEiJ の統合 ROM（1 MiB）なら IPLROM.DAT または XEIJROM.DAT の 1 ファイルだけで起動できます。\n保存先：「MPX68K for iOS」→「MPX68K」"
        let alert = UIAlertController(title: "ROM ファイルが必要です", message: message, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "ROM ファイルを選択…", style: .default) { [weak self] _ in
            self?.presentROMPicker(missing, completion: completion)
        })
        if missing.contains("IPLROM.DAT") {
            alert.addAction(UIAlertAction(title: "配布サイトから IPL-ROM を取得…", style: .default) { [weak self] _ in
                self?.confirmIPLROMDownload(missing, completion: completion)
            })
        }
        alert.addAction(UIAlertAction(title: canStartWithoutPicking() ? "内蔵フォントで起動" : "キャンセル",
                                      style: .cancel) { [weak self] _ in
            self?.finishROMPrompt(completion)
        })
        present(alert, animated: true)
    }

    // MARK: - Downloading Sharp's free-release IPL-ROM

    private func confirmIPLROMDownload(_ missing: [String], completion: @escaping (Bool) -> Void) {
        let alert = UIAlertController(
            title: "IPL-ROM を取得",
            message: "X68000 LIBRARY（retropc.net）から、シャープが無償公開した X68000 EXPERT の IPL-ROM 1.0（\(SharpIPLROMDownload.archiveName)、約 67 KB）をダウンロードします。\n配布サイトは暗号化通信に対応していないため、取得後に内容を照合し、一致したときだけ使います。\n保存の前に許諾条件を表示します。",
            preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "ダウンロード", style: .default) { [weak self] _ in
            self?.downloadIPLROM(missing, completion: completion)
        })
        alert.addAction(UIAlertAction(title: "戻る", style: .cancel) { [weak self] _ in
            self?.promptForMissingROMFiles(missing, completion: completion)
        })
        present(alert, animated: true)
    }

    private func downloadIPLROM(_ missing: [String], completion: @escaping (Bool) -> Void) {
        let progress = UIAlertController(title: "ダウンロード中…", message: nil, preferredStyle: .alert)
        present(progress, animated: true)
        Task { @MainActor [weak self] in
            let result: Result<SharpIPLROMDownload.Package, Error>
            do {
                result = .success(try await SharpIPLROMDownload.download())
            } catch {
                result = .failure(error)
            }
            progress.dismiss(animated: true) {
                guard let self else { return }
                switch result {
                case .success(let package):
                    self.presentIPLROMTerms(package, missing: missing, completion: completion)
                case .failure(let error):
                    self.showIPLROMDownloadProblem(error, missing: missing, completion: completion)
                }
            }
        }
    }

    /// Shows the licence from the archive; the ROM is saved only on agreement.
    private func presentIPLROMTerms(_ package: SharpIPLROMDownload.Package, missing: [String],
                                    completion: @escaping (Bool) -> Void) {
        let terms = IPLROMTermsViewController(terms: package.terms)
        terms.onDecision = { [weak self] agreed in
            guard let self else { return }
            self.dismiss(animated: true) {
                guard agreed else {
                    self.promptForMissingROMFiles(missing, completion: completion)
                    return
                }
                guard let fileSystem = self.gameScene?.fileSystem else {
                    completion(false)
                    return
                }
                do {
                    try fileSystem.installDownloadedIPLROM(package)
                } catch {
                    self.showIPLROMDownloadProblem(error, missing: missing, completion: completion)
                    return
                }
                // CGROM.DAT may still be missing: ask for it the usual way.
                self.promptForMissingROMFiles(fileSystem.missingROMFilenames(), completion: completion)
            }
        }
        let navigation = UINavigationController(rootViewController: terms)
        navigation.modalPresentationStyle = .formSheet
        navigation.isModalInPresentation = true
        present(navigation, animated: true)
    }

    private func showIPLROMDownloadProblem(_ error: Error, missing: [String], completion: @escaping (Bool) -> Void) {
        let alert = UIAlertController(title: "IPL-ROM を取得できませんでした",
                                      message: error.localizedDescription, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "OK", style: .default) { [weak self] _ in
            self?.promptForMissingROMFiles(missing, completion: completion)
        })
        present(alert, animated: true)
    }

    /// True when only CGROM.DAT is missing, which GeneratedCGROM replaces.
    private func canStartWithoutPicking() -> Bool {
        gameScene?.fileSystem?.missingRequiredROMFilenames().isEmpty ?? false
    }

    /// Ends the ROM prompt with what the user has given. When only CGROM.DAT
    /// is still missing, the emulator starts with the generated font and the
    /// prompt stops asking for CGROM.DAT.
    private func finishROMPrompt(_ completion: @escaping (Bool) -> Void) {
        guard let fileSystem = gameScene?.fileSystem, fileSystem.missingRequiredROMFilenames().isEmpty else {
            completion(false)
            return
        }
        if !fileSystem.missingROMFilenames().isEmpty {
            fileSystem.acceptGeneratedCGROM()
        }
        completion(true)
    }

    private func presentROMPicker(_ missing: [String], completion: @escaping (Bool) -> Void) {
        presentDocumentPicker(contentTypes: [.data], allowsMultipleSelection: true) { [weak self] urls in
            guard let self else { return }
            guard let urls, !urls.isEmpty else {
                self.finishROMPrompt(completion)
                return
            }
            guard let fileSystem = self.gameScene?.fileSystem else {
                completion(false)
                return
            }
            do {
                _ = try fileSystem.importROMFiles(urls, requiredFilenames: missing)
                let remaining = fileSystem.missingRequiredROMFilenames()
                if remaining.isEmpty {
                    self.finishROMPrompt(completion)
                } else {
                    self.showROMImportProblem(
                        "\(remaining.joined(separator: " と ")) がまだ見つかりません。ファイル名を確認するか、1 MiB の IPLROM.DAT または XEIJROM.DAT を選んでください。",
                        missing: fileSystem.missingROMFilenames(), completion: completion)
                }
            } catch {
                self.showROMImportProblem(error.localizedDescription, missing: missing, completion: completion)
            }
        }
    }

    private func showROMImportProblem(_ message: String, missing: [String], completion: @escaping (Bool) -> Void) {
        let alert = UIAlertController(title: "ROM を取り込めませんでした", message: message, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "選び直す", style: .default) { [weak self] _ in
            self?.presentROMPicker(missing, completion: completion)
        })
        alert.addAction(UIAlertAction(title: "キャンセル", style: .cancel) { [weak self] _ in
            self?.finishROMPrompt(completion)
        })
        present(alert, animated: true)
    }

    // MARK: - Document picker

    private func presentDocumentPicker(contentTypes: [UTType], allowsMultipleSelection: Bool,
                                       completion: @escaping ([URL]?) -> Void) {
        let picker = UIDocumentPickerViewController(forOpeningContentTypes: contentTypes, asCopy: true)
        picker.allowsMultipleSelection = allowsMultipleSelection
        let handler = DocumentPickerHandler { [weak self] urls in
            self?.documentPickerHandler = nil
            completion(urls)
        }
        documentPickerHandler = handler
        picker.delegate = handler
        present(picker, animated: true)
    }

    /// 次回起動時に自動マウントできるよう、選ばれたディスクを Documents/MPX68K に置く。
    private func importIntoDocuments(_ url: URL) -> URL {
        guard let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first else {
            return url
        }
        let folder = documents.appendingPathComponent("MPX68K", isDirectory: true)
        let destination = folder.appendingPathComponent(url.lastPathComponent)
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            if FileManager.default.fileExists(atPath: destination.path) {
                _ = try FileManager.default.replaceItemAt(destination, withItemAt: url)
            } else {
                try FileManager.default.moveItem(at: url, to: destination)
            }
            return destination
        } catch {
            errorLog("Failed to import disk image: \(error)", category: .fileSystem)
            return url
        }
    }

    // MARK: - Scene lifecycle

    func sceneWillResignActive() {
        // Re-enable the idle timer so the device can sleep normally
        // whenever this app is not the active foreground app.
        UIApplication.shared.isIdleTimerDisabled = false
        // The releases may never arrive while the app is inactive, so let go of everything now.
        touchMouse?.cancelInput()
        virtualPad.releaseAll()
        fullKeyboard.releaseAll()
        releaseHardwareKeys()
        gameScene?.applicationWillResignActive()
    }

    func sceneDidBecomeActive() {
        // Keep the screen awake while the emulator is in use: the system
        // auto-lock must not blank the display mid-game. (The power button
        // still sleeps the device; this only disables the idle timer.)
        UIApplication.shared.isIdleTimerDisabled = true
        gameScene?.applicationDidBecomeActive()
    }

    func sceneWillEnterForeground() {
        gameScene?.applicationWillEnterForeground()
    }

    func saveState() {
        gameScene?.fileSystem?.saveSRAM()
        if Self.hasBootMedia() {
            DiskStateManager.shared.saveCurrentState()
        }
    }

    // MARK: - Appearance

    override var prefersStatusBarHidden: Bool { true }

    override var prefersHomeIndicatorAutoHidden: Bool { true }

    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .all }

    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { .all }

    // MARK: - Hardware keyboard

    override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        let unhandled = presses.filter { !keyDown($0) }
        if !unhandled.isEmpty {
            super.pressesBegan(unhandled, with: event)
        }
    }

    override func pressesEnded(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        let unhandled = presses.filter { !keyUp($0) }
        if !unhandled.isEmpty {
            super.pressesEnded(unhandled, with: event)
        }
    }

    override func pressesCancelled(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        let unhandled = presses.filter { !keyUp($0) }
        if !unhandled.isEmpty {
            super.pressesCancelled(unhandled, with: event)
        }
    }

    private func keyDown(_ press: UIPress) -> Bool {
        guard let key = press.key else { return false }
        let usage = key.keyCode

        // The Zero 2 never sends modifiers: CTRL+C and the like come from a real keyboard.
        if usesZero2Pad, key.modifierFlags.isDisjoint(with: [.control, .alternate, .command]),
           let button = iOSKeyMap.zero2Button(for: usage) {
            gameScene?.joycontroller?.keyboardPad.insert(button)
            return true
        }
        if iOSKeyMap.isShift(usage) {
            physicalShiftKeys.insert(usage)
            setX68Shift(true)
            return true
        }
        if let code = iOSKeyMap.specialKeyCode(for: usage) {
            X68000_Key_Down(code)
            pressedKeyCodes[usage] = code
            return true
        }

        // With CTRL held, `characters` is a control code; use the plain key.
        let text = key.modifierFlags.contains(.control) ? key.charactersIgnoringModifiers : key.characters
        guard let character = text.first, let mapped = iOSKeyMap.characterKey(for: character) else {
            if let code = iOSKeyMap.jisKeyCode(for: usage) {
                X68000_Key_Down(code)
                pressedKeyCodes[usage] = code
                return true
            }
            return false
        }
        // Letters follow the SHIFT key as pressed (CAPS is forwarded to the X68000).
        // Symbols use the SHIFT state the X68000 JIS layout needs for that character.
        if !character.isLetter {
            setX68Shift(mapped.shift)
        }
        X68000_Key_Down(mapped.code)
        pressedKeyCodes[usage] = mapped.code
        return true
    }

    private func keyUp(_ press: UIPress) -> Bool {
        guard let usage = press.key?.keyCode else { return false }

        // Whatever the setting is now, a key that went down as a pad button comes up as one.
        if let button = iOSKeyMap.zero2Button(for: usage),
           gameScene?.joycontroller?.keyboardPad.remove(button) != nil {
            return true
        }
        if iOSKeyMap.isShift(usage) {
            physicalShiftKeys.remove(usage)
            setX68Shift(!physicalShiftKeys.isEmpty)
            return true
        }
        guard let code = pressedKeyCodes.removeValue(forKey: usage) else { return false }
        X68000_Key_Up(code)
        // Put SHIFT back to what the user is actually holding.
        setX68Shift(!physicalShiftKeys.isEmpty)
        return true
    }

    private func releaseHardwareKeys() {
        gameScene?.joycontroller?.keyboardPad = []
        pressedKeyCodes.values.forEach { X68000_Key_Up($0) }
        pressedKeyCodes.removeAll()
        physicalShiftKeys.removeAll()
        setX68Shift(false)
    }

    private func setX68Shift(_ down: Bool) {
        guard down != x68ShiftDown else { return }
        x68ShiftDown = down
        if down {
            X68000_Key_Down(iOSKeyMap.shiftKey)
        } else {
            X68000_Key_Up(iOSKeyMap.shiftKey)
        }
    }
}

/// Forwards a document picker's result to a closure (nil when cancelled).
private final class DocumentPickerHandler: NSObject, UIDocumentPickerDelegate {
    private let completion: ([URL]?) -> Void

    init(completion: @escaping ([URL]?) -> Void) {
        self.completion = completion
    }

    func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
        completion(urls)
    }

    func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
        completion(nil)
    }
}

/// Pre-iOS 27.1 layout: the controls simply lie on top of the screen.
private final class OverlayContainerViewController: UIViewController {
    private let screen: UIViewController
    private let controls: UIViewController

    init(screen: UIViewController, controls: UIViewController) {
        self.screen = screen
        self.controls = controls
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        for child in [screen, controls] {
            addChild(child)
            child.view.frame = view.bounds
            child.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            view.addSubview(child.view)
            child.didMove(toParent: self)
        }
    }
}

// MARK: - IPL-ROM licence

/// Shows 許諾条件.txt from Sharp's archive with agree / decline buttons.
private final class IPLROMTermsViewController: UIViewController {
    private let terms: String
    var onDecision: ((Bool) -> Void)?

    init(terms: String) {
        self.terms = terms
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "許諾条件"
        view.backgroundColor = .systemBackground

        let note = UILabel()
        note.text = "IPL-ROM の配布に添付されている許諾条件です。シャープ X シリーズとそのエミュレータでの使用に限られ、有償での配布はできません。同意すると MPX68K フォルダに IPLROM.DAT と許諾条件を保存します。"
        note.font = .preferredFont(forTextStyle: .footnote)
        note.textColor = .secondaryLabel
        note.numberOfLines = 0

        // The licence is hard-wrapped at about 76 columns; keep its lines and
        // scroll sideways rather than re-wrapping them mid-sentence.
        let text = UILabel()
        text.text = terms
        text.numberOfLines = 0
        text.font = .monospacedSystemFont(ofSize: 13, weight: .regular)
        text.translatesAutoresizingMaskIntoConstraints = false

        let scroll = UIScrollView()
        scroll.backgroundColor = .secondarySystemBackground
        scroll.layer.cornerRadius = 8
        scroll.addSubview(text)
        let content = scroll.contentLayoutGuide
        NSLayoutConstraint.activate([
            text.topAnchor.constraint(equalTo: content.topAnchor, constant: 12),
            text.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -12),
            text.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 12),
            text.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -12),
        ])

        let stack = UIStackView(arrangedSubviews: [note, scroll])
        stack.axis = .vertical
        stack.spacing = 12
        stack.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(stack)
        let guide = view.layoutMarginsGuide
        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor, constant: 12),
            stack.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor, constant: -12),
            stack.leadingAnchor.constraint(equalTo: guide.leadingAnchor),
            stack.trailingAnchor.constraint(equalTo: guide.trailingAnchor),
        ])

        navigationItem.leftBarButtonItem = UIBarButtonItem(
            title: "同意しない", primaryAction: UIAction { [weak self] _ in self?.onDecision?(false) })
        navigationItem.rightBarButtonItem = UIBarButtonItem(
            title: "同意して保存", primaryAction: UIAction { [weak self] _ in self?.onDecision?(true) })
        navigationItem.rightBarButtonItem?.style = .done
    }
}
