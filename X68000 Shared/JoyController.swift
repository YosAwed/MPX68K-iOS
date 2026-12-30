//
//  JoyController.swift
//  X68000
//
//  Created by GOROman on 2020/03/30.
//  Copyright © 2020 GOROman. All rights reserved.
//

import GameController
import UserNotifications

let  JOY_UP   : UInt8 = 0x01
let  JOY_DOWN : UInt8 = 0x02
let  JOY_LEFT : UInt8 = 0x04
let  JOY_RIGHT: UInt8 = 0x08
let  JOY_TRG2 : UInt8 = 0x20
let  JOY_TRG1 : UInt8 = 0x40

// 連射用
let RAPID_FIRE_INTERVAL = 1.0 / 30;   //　連写速度 sec

#if os(iOS)
struct CyberStickInput: Equatable {
    // Active-high counterparts of Sharp AJOY.X's individual trigger bits.
    enum Button: UInt16 {
        case a = 0x800, b = 0x400, aPrime = 0x200, bPrime = 0x100
        case c = 0x20, d = 0x10, e1 = 8, e2 = 4, start = 2, select = 1
    }

    var x: Float = 0
    var y: Float = 0
    var buttons: UInt16 = 0

    // Invert before quantizing: there are 128 steps below centre and only 127 above.
    static func axis(_ value: Float, gain: Float) -> UInt8 {
        let amount = min(1, max(0, (abs(value) - 0.08) / 0.92) * gain)
        return UInt8((128 + amount * (value < 0 ? -128 : 127)).rounded())
    }

    var isDeflected: Bool {
        abs(x) > 0.08 || abs(y) > 0.08
    }
}

/// The buttons of a small pad that connects as a keyboard, by the label printed on them.
enum KeyboardPadButton: Hashable {
    case up, down, left, right
    case a, b, x, y, l, r, start, select
}

extension CyberStickInput {
    init(keyboardPad: Set<KeyboardPadButton>) {
        func axis(_ negative: KeyboardPadButton, _ positive: KeyboardPadButton) -> Float {
            (keyboardPad.contains(positive) ? 1 : 0) - (keyboardPad.contains(negative) ? 1 : 0)
        }
        self.init(x: axis(.left, .right), y: axis(.up, .down))
        let triggers: [(KeyboardPadButton, Button)] = [
            (.a, .a), (.b, .b), (.x, .c), (.y, .d),
            (.l, .e1), (.r, .e2), (.start, .start), (.select, .select),
        ]
        for (button, trigger) in triggers where keyboardPad.contains(button) {
            buttons |= trigger.rawValue
        }
    }
}

/// The XE-1AJ's own switches and special modes (manual chapters 3 and 6), saved per device.
struct CyberStickSettings: Equatable {
    /// Trigger A / B: the stick's rapid-fire switches (MANUAL, AUTO, HOLD).
    enum FireMode: Int, CaseIterable {
        case normal, rapid, hold

        var title: String {
            switch self {
            case .normal: return "通常"
            case .rapid: return "連射（押している間）"
            case .hold: return "連射固定（押さなくても連射）"
            }
        }
        /// Shown under the button's letter on the virtual pad.
        var badge: String? {
            switch self {
            case .normal: return nil
            case .rapid: return "連射"
            case .hold: return "固定"
            }
        }
    }

    static let rapidRates = [8, 12, 16]
    static let stickGains: [Float] = [1, 1.5, 2]

    var fireA = FireMode.normal
    var fireB = FireMode.normal
    /// Presses per second while rapid fire is on (the TRIGGER SPEED volumes).
    var rapidRate = 12
    /// Stick movement multiplier: 1, 1.5 (AP mode) or 2 (double movement mode).
    var stickGain: Float = 1
    var invertsStickY = false
    var invertsThrottle = false
    /// The analog stick centres itself where the thumb lands instead of a fixed spot.
    var floatingStick = false
    /// A′ / B′ are bits of the protocol, not buttons on the XE-1AJ; hidden by default.
    var showsPrimeButtons = false

    /// Read by the controller input path; changed only through `save()`.
    private(set) static var current = CyberStickSettings.load()

    private enum Key {
        static let fireA = "ios_cyber_fire_a", fireB = "ios_cyber_fire_b"
        static let rapidRate = "ios_cyber_rapid_rate", stickGain = "ios_cyber_stick_gain"
        static let invertsStickY = "ios_cyber_invert_y", invertsThrottle = "ios_cyber_invert_throttle"
        static let floatingStick = "ios_cyber_floating_stick", showsPrimeButtons = "ios_cyber_prime_buttons"
    }

    static func load() -> CyberStickSettings {
        let defaults = UserDefaults.standard
        var settings = CyberStickSettings()
        settings.fireA = FireMode(rawValue: defaults.integer(forKey: Key.fireA)) ?? .normal
        settings.fireB = FireMode(rawValue: defaults.integer(forKey: Key.fireB)) ?? .normal
        let rate = defaults.integer(forKey: Key.rapidRate)
        settings.rapidRate = rapidRates.contains(rate) ? rate : 12
        let gain = defaults.float(forKey: Key.stickGain)
        settings.stickGain = stickGains.contains(gain) ? gain : 1
        settings.invertsStickY = defaults.bool(forKey: Key.invertsStickY)
        settings.invertsThrottle = defaults.bool(forKey: Key.invertsThrottle)
        settings.floatingStick = defaults.bool(forKey: Key.floatingStick)
        settings.showsPrimeButtons = defaults.bool(forKey: Key.showsPrimeButtons)
        return settings
    }

    func save() {
        let defaults = UserDefaults.standard
        defaults.set(fireA.rawValue, forKey: Key.fireA)
        defaults.set(fireB.rawValue, forKey: Key.fireB)
        defaults.set(rapidRate, forKey: Key.rapidRate)
        defaults.set(stickGain, forKey: Key.stickGain)
        defaults.set(invertsStickY, forKey: Key.invertsStickY)
        defaults.set(invertsThrottle, forKey: Key.invertsThrottle)
        defaults.set(floatingStick, forKey: Key.floatingStick)
        defaults.set(showsPrimeButtons, forKey: Key.showsPrimeButtons)
        Self.current = self
    }

    /// Sends the rapid-fire switches to the core, which times them in emulated CPU cycles.
    func applyRapidFire() {
        var rapid: UInt16 = 0
        var hold: UInt16 = 0
        for (mode, button) in [(fireA, CyberStickInput.Button.a), (fireB, CyberStickInput.Button.b)] {
            switch mode {
            case .normal: break
            case .rapid: rapid |= button.rawValue
            case .hold: hold |= button.rawValue
            }
        }
        X68000_Joystick_SetCyberRapid(0, rapid, hold, UInt32(rapidRate))
    }
}
#endif

class JoyController {
    #if os(iOS)
    // Keep each digital source separate so disconnecting or releasing one
    // cannot cancel the same button held on another pad.
    private struct DigitalInput {
        var bits: UInt8 = 0
        var rapid: UInt8 = 0
    }
    private var digitalPads: [ObjectIdentifier: DigitalInput] = [:]
    private var rapidTimers: [UInt8: Timer] = [:]
    private var rapidBits: UInt8 = 0
    var digitalTouch: UInt8 = 0 {
        didSet { sendDigitalInput() }
    }
    /// Buttons held on a pad that connects as a keyboard (8BitDo Zero 2, R + START).
    /// The mapping matches a game controller's: X / Y are rapid-fire A / B on the standard joystick.
    var keyboardPad: Set<KeyboardPadButton> = [] {
        didSet {
            guard keyboardPad != oldValue else { return }
            sendDigitalInput()
            sendCyberInput()
        }
    }
    private weak var activeController: GCController?
    private var cyberGamepad = CyberStickInput()
    var cyberTouch = CyberStickInput() {
        didSet { sendCyberInput() }
    }

    /// Resends the stick after its settings change.
    func cyberSettingsChanged() {
        sendCyberInput()
    }

    private func sendCyberInput() {
        guard X68000_Joystick_IsCyberStick(0) != 0 else { return }
        let keyboard = CyberStickInput(keyboardPad: keyboardPad)
        let stick = cyberTouch.isDeflected ? cyberTouch : (keyboard.isDeflected ? keyboard : cyberGamepad)
        let settings = CyberStickSettings.current
        let y = settings.invertsStickY ? -stick.y : stick.y
        X68000_Joystick_SetCyberInput(0,
                                      CyberStickInput.axis(stick.x, gain: settings.stickGain),
                                      CyberStickInput.axis(y, gain: settings.stickGain),
                                      cyberTouch.buttons | cyberGamepad.buttons | keyboard.buttons)
    }

    func joystickModeChanged() {
        let controllers = GCController.controllers()
        let active = activeController ?? controllers.first
        resetControllerInput()
        // Remove handlers for the previous mode, including buttons with no new mapping.
        let cyber = X68000_Joystick_IsCyberStick(0) != 0
        for controller in controllers {
            clearHandlers(controller)
            if !cyber && controller !== active {
                registerGameController(controller)
            }
        }
        if let active {
            registerGameController(active)
        }
    }

    private func clearHandlers(_ controller: GCController) {
        let profile = controller.physicalInputProfile
        profile.buttons.values.forEach { $0.valueChangedHandler = nil }
        profile.dpads.values.forEach { $0.valueChangedHandler = nil }
    }

    private func resetControllerInput() {
        digitalPads.removeAll()
        sendDigitalInput()
        cyberGamepad = CyberStickInput()
        sendCyberInput()
    }

    private func sendDigitalInput() {
        var bits = digitalTouch
        var rapid: UInt8 = 0
        for input in Array(digitalPads.values) + [keyboardPadInput] {
            bits |= input.bits
            rapid |= input.rapid
        }
        for trigger in [JOY_TRG2, JOY_TRG1] {
            if rapid & trigger == 0 {
                rapidTimers.removeValue(forKey: trigger)?.invalidate()
                rapidBits &= ~trigger
            } else if rapidTimers[trigger] == nil {
                rapidBits |= trigger
                rapidTimers[trigger] = Timer.scheduledTimer(withTimeInterval: RAPID_FIRE_INTERVAL,
                                                            repeats: true) { [weak self] timer in
                    guard let self else { timer.invalidate(); return }
                    self.rapidBits ^= trigger
                    self.sendDigitalInput()
                }
            }
        }
        joydata = bits | rapidBits
        X68000_Joystick_Set(0, joydata)
    }

    private var keyboardPadInput: DigitalInput {
        // The CYBER STICK gets these buttons in sendCyberInput; the core would add digital bits to them.
        guard X68000_Joystick_IsCyberStick(0) == 0 else { return DigitalInput() }
        var input = DigitalInput()
        for button in keyboardPad {
            switch button {
            case .up: input.bits |= JOY_UP
            case .down: input.bits |= JOY_DOWN
            case .left: input.bits |= JOY_LEFT
            case .right: input.bits |= JOY_RIGHT
            case .a: input.bits |= JOY_TRG2
            case .b, .l, .r: input.bits |= JOY_TRG1
            case .x: input.rapid |= JOY_TRG2
            case .y: input.rapid |= JOY_TRG1
            case .start, .select: break     // CYBER STICK only
            }
        }
        return input
    }

    // Sample held inputs on binding as well as on change. GameController doesn't
    // deliver a new press just because the emulated joystick changed modes.
    private func updateDigitalPad(_ controller: GCController) {
        let id = ObjectIdentifier(controller)
        guard digitalPads[id] != nil else { return }
        var input = DigitalInput()
        if let pad = controller.extendedGamepad {
            let dpad = pad.dpad
            let direction = dpad.xAxis.value != 0 || dpad.yAxis.value != 0 ? dpad : pad.leftThumbstick
            input.bits = digitalDirection(direction)
            if pad.buttonA.isPressed || pad.leftTrigger.isPressed || pad.rightTrigger.isPressed {
                input.bits |= JOY_TRG2
            }
            if pad.buttonB.isPressed || pad.leftShoulder.isPressed || pad.rightShoulder.isPressed {
                input.bits |= JOY_TRG1
            }
            if pad.buttonX.isPressed { input.rapid |= JOY_TRG2 }
            if pad.buttonY.isPressed { input.rapid |= JOY_TRG1 }
        } else if let pad = controller.microGamepad {
            input.bits = digitalDirection(pad.dpad)
            if pad.buttonA.isPressed { input.bits |= JOY_TRG2 }
            if pad.buttonX.isPressed { input.bits |= JOY_TRG1 }
        }
        digitalPads[id] = input
        sendDigitalInput()
    }

    private func digitalDirection(_ direction: GCControllerDirectionPad) -> UInt8 {
        let x = direction.xAxis.value, y = direction.yAxis.value
        var bits: UInt8 = 0
        if x < -0.5 { bits |= JOY_LEFT }
        if x > 0.5 { bits |= JOY_RIGHT }
        if y < -0.5 { bits |= JOY_DOWN }
        if y > 0.5 { bits |= JOY_UP }
        return bits
    }

    private func bindCyberStick(_ pad: GCExtendedGamepad) {
        let buttons: [(GCControllerButtonInput?, CyberStickInput.Button)] = [
            (pad.buttonA, .a), (pad.buttonB, .b), (pad.buttonX, .c), (pad.buttonY, .d),
            (pad.leftShoulder, .e1), (pad.rightShoulder, .e2),
            (pad.leftTrigger, .aPrime), (pad.rightTrigger, .bPrime),
            (pad.buttonMenu, .start), (pad.buttonOptions, .select)
        ]
        let updateStick: GCControllerDirectionPadValueChangedHandler = { [weak self, weak pad] _, _, _ in
            guard let self, let pad, pad === self.activeController?.extendedGamepad else { return }
            let dpad = pad.dpad
            let stick = dpad.xAxis.value != 0 || dpad.yAxis.value != 0 ? dpad : pad.leftThumbstick
            self.cyberGamepad.x = stick.xAxis.value
            self.cyberGamepad.y = -stick.yAxis.value
            self.sendCyberInput()
        }
        pad.leftThumbstick.valueChangedHandler = updateStick
        pad.dpad.valueChangedHandler = updateStick
        for (button, trigger) in buttons {
            button?.valueChangedHandler = { [weak self, weak pad] _, _, pressed in
                guard let self, let pad, pad === self.activeController?.extendedGamepad else { return }
                if pressed {
                    self.cyberGamepad.buttons |= trigger.rawValue
                } else {
                    self.cyberGamepad.buttons &= ~trigger.rawValue
                }
                self.sendCyberInput()
            }
            if button?.isPressed == true { cyberGamepad.buttons |= trigger.rawValue }
        }
        updateStick(pad.leftThumbstick, 0, 0)
    }
    #endif

    var joydata : UInt8 = 0x00
    
    func initNotificationSetupCheck() {
        UNUserNotificationCenter.current().requestAuthorization(options: [.alert])
        { (success, error) in
            if success {
                debugLog("Notification permission granted", category: .input)
            } else {
                warningLog("Notification permission denied", category: .input)
            }
        }
    }
    enum Status {
        case Unknown
        case Connected
        case Disconnected
    }
    var event : Optional<(Status) -> Void>
    
    init() {
        event = nil
    }
    //callback: () -> Void
    // Setup: Game Controller
    func setup( callback: @escaping (Status) -> Void ) {
        self.event = callback

        #if os(macOS)
        initNotificationSetupCheck()
        #endif
        
        NotificationCenter.default.addObserver(
            self, selector: #selector(self.handleControllerDidConnect),
            name: NSNotification.Name.GCControllerDidConnect, object: nil)
        
        NotificationCenter.default.addObserver(
            self, selector: #selector(self.handleControllerDidDisconnect),
            name: NSNotification.Name.GCControllerDidDisconnect, object: nil)
        
        #if os(iOS)
        joystickModeChanged()
        #else
        guard let controller = GCController.controllers().first else {
            return
        }
        registerGameController(controller)
        #endif
    }
    
    // Notification: Connection
    @objc
    func handleControllerDidConnect(_ notification: Notification){
        self.event?(.Connected)
        debugLog("Game controller connection notified", category: .input)

        guard let gameController = notification.object as? GCController else {
            return
        }

        registerGameController(gameController)
    }
    
    // Notification: Disconnection
    @objc
    func handleControllerDidDisconnect(_ notification: Notification){
        self.event?(.Disconnected)
        debugLog("Game controller disconnection notified", category: .input)
        
        guard let gameController = notification.object as? GCController else {
            return
        }
        
        #if os(iOS)
        clearHandlers(gameController)
        digitalPads.removeValue(forKey: ObjectIdentifier(gameController))
        sendDigitalInput()
        guard gameController === activeController else { return }
        let replacement = GCController.controllers().first { $0 !== gameController }
        if X68000_Joystick_IsCyberStick(0) != 0 {
            unregisterGameController()
            if let replacement { registerGameController(replacement) }
        } else {
            activeController = replacement
        }
        #else
        unregisterGameController()

        for controller: GCController in GCController.controllers() where gameController != controller {
            registerGameController(controller)
        }
        #endif
    }

    // Connection
    func registerGameController(_ gameController: GCController){
#if false
        let center = UNUserNotificationCenter.current()
        // ① NotificationContent
        let content = UNMutableNotificationContent()
        content.title = "サンプルのローカルPushです"
        content.subtitle = "サンプルのsubtitleです"
        content.body = "サンプルのbodyです"
        content.badge = 1
//        content.sound = .default()

        // ② NotificationTrigger
        let trigger = UNTimeIntervalNotificationTrigger(timeInterval: 5, repeats: false)

        // ③ NotificationRequest
        let request = UNNotificationRequest(identifier: "SamplePush", content: content, trigger: trigger)

        // ④ 通知の追加
        center.add(request)
#endif
        #if os(iOS)
        if activeController !== gameController {
            if X68000_Joystick_IsCyberStick(0) != 0, let previous = activeController {
                clearHandlers(previous)
                resetControllerInput()
            }
            activeController = gameController
        }
        if X68000_Joystick_IsCyberStick(0) != 0, let pad = gameController.extendedGamepad {
            bindCyberStick(pad)
            return
        }
        #endif
        infoLog("Game controller connected", category: .input)
        infoLog("Name: \(gameController.vendorName ?? gameController.productCategory)", category: .input)
        infoLog("Category: \(gameController.productCategory)", category: .input)
//        print("PlayerIndex: \(gameController.playerIndex)")
        
        var leftThumbstick:  GCControllerDirectionPad?
        var rightThumbstick: GCControllerDirectionPad?
        var directionPad:    GCControllerDirectionPad?
        
        var buttonA: GCControllerButtonInput?
        var buttonB: GCControllerButtonInput?
        var buttonX: GCControllerButtonInput?
        var buttonY: GCControllerButtonInput?
        
        var leftShoulder:  GCControllerButtonInput?
        var rightShoulder: GCControllerButtonInput?
        var leftTrigger:   GCControllerButtonInput?
        var rightTrigger:  GCControllerButtonInput?
        
        var buttonMenu:    GCControllerButtonInput?
        var buttonOptions: GCControllerButtonInput?
        
        // Extended Gamepad
        if let gamepad = gameController.extendedGamepad {
            
            directionPad    = gamepad.dpad
            leftThumbstick  = gamepad.leftThumbstick
            rightThumbstick = gamepad.rightThumbstick
            
            buttonA = gamepad.buttonA
            buttonB = gamepad.buttonB
            buttonX = gamepad.buttonX
            buttonY = gamepad.buttonY

            leftShoulder  = gamepad.leftShoulder
            rightShoulder = gamepad.rightShoulder
            leftTrigger   = gamepad.leftTrigger
            rightTrigger  = gamepad.rightTrigger

            buttonMenu    = gamepad.buttonMenu
            buttonOptions = gamepad.buttonOptions
            
        // Micro Controller (Siri Remote)
        }else if let gamepad = gameController.microGamepad {
            // Support Rotation
            gamepad.allowsRotation = true
            
            directionPad = gamepad.dpad
            buttonA = gamepad.buttonA
            buttonB = gamepad.buttonX
            
            buttonMenu = gamepad.buttonMenu
        }
        #if os(iOS)
        let update = { [weak self, weak gameController] in
            guard let self, let gameController else { return }
            self.updateDigitalPad(gameController)
        }
        for pad in [directionPad, leftThumbstick] {
            pad?.valueChangedHandler = { _, _, _ in update() }
        }
        for button in [buttonA, buttonB, buttonX, buttonY, leftShoulder, rightShoulder, leftTrigger, rightTrigger] {
            button?.valueChangedHandler = { _, _, _ in update() }
        }
        buttonMenu?.valueChangedHandler = buttonResetScene()
        buttonOptions?.valueChangedHandler = buttonPutBox()
        digitalPads[ObjectIdentifier(gameController)] = DigitalInput()
        update()
        #else
        // Direction Pad
        directionPad!.valueChangedHandler = directionPadValue()
                
        // Stick
        if leftThumbstick != nil {
            leftThumbstick!.valueChangedHandler = directionPadValue()
        }
        
        if rightThumbstick != nil {
            rightThumbstick!.valueChangedHandler = cameraDirection()
        }
        
        // Buttons
        buttonMenu!.valueChangedHandler = buttonResetScene()
        buttonA!.valueChangedHandler = onButtonB()
        buttonB!.valueChangedHandler = onButtonA()
        
        if buttonX != nil {
            //buttonX!.valueChangedHandler = buttonPutBox()
            buttonX!.valueChangedHandler = rapidFireButton(JOY_TRG2)  // RAPID FIRE A
        }
        
        if buttonY != nil {
            //buttonY!.valueChangedHandler = buttonResetScene()
            buttonY!.valueChangedHandler = rapidFireButton(JOY_TRG1)  // RAPI FIRE B
        }
        
        // Shoulder
        if leftTrigger != nil {
            leftShoulder!.valueChangedHandler = onButtonA()
        }
        
        if leftTrigger != nil {
            rightShoulder!.valueChangedHandler = onButtonA()
        }
        
        // Trigger
        if leftTrigger != nil {
            leftTrigger!.valueChangedHandler = onButtonB()
        }
        
        if rightTrigger != nil {
            rightTrigger!.valueChangedHandler = onButtonB()
        }
        
        // Option
        if buttonOptions != nil {
            buttonOptions!.valueChangedHandler = buttonPutBox()
        }
#endif
        
    }
    
    // Disconnection
    func unregisterGameController() {
        #if os(iOS)
        activeController = nil
        resetControllerInput()
        #endif
        infoLog("Game controller disconnected", category: .input)
    }
    func JoySet(_ port:UInt8,_ type:UInt8,_ pressed: Bool )
    {
        if ( pressed ) {
            joydata |= type
        } else {
            joydata &= ~type
        }
        X68000_Joystick_Set(port, joydata)

    }

    // Closure: DirectionPad
    func directionPadValue() -> GCControllerDirectionPadValueChangedHandler {
        return {(_ dpad: GCControllerDirectionPad, _ xValue: Float, _ yValue: Float) -> Void in

//            print(dpad)
            self.JoySet(0, JOY_UP,    ( yValue >  0.5 ) )
            self.JoySet(0, JOY_DOWN,  ( yValue < -0.5 ) )
            self.JoySet(0, JOY_LEFT,  ( xValue < -0.5 ) )
            self.JoySet(0, JOY_RIGHT, ( xValue >  0.5 ) )
        }
    }
    
    // Closure: Camera Direction
    func cameraDirection() -> GCControllerDirectionPadValueChangedHandler {
        return {(_ dpad: GCControllerDirectionPad, _ xValue: Float, _ yValue: Float) -> Void in
//            self.cameraDirection = SIMD2<Float>(xValue, yValue)
        }
    }
    
    // Closure: B
    func onButtonB() -> GCControllerButtonValueChangedHandler {
        return {(_ button: GCControllerButtonInput, _ value: Float, _ pressed: Bool) -> Void in
            // ❌
            self.JoySet(0, JOY_TRG2, pressed )
        }
    }
    // Closure: Hide
    func onButtonA() -> GCControllerButtonValueChangedHandler {
        return {(_ button: GCControllerButtonInput, _ value: Float, _ pressed: Bool) -> Void in
            // ○
            self.JoySet(0, JOY_TRG1, pressed )
        }
    }
    
    // RAPID FIRE BUTTON
    //
    func rapidFireButton(_ trigger:UInt8) -> GCControllerButtonValueChangedHandler {
        var timer: Timer?   // 停止用に Timer を closure に保存
        return {(_ button: GCControllerButtonInput, _ value: Float, _ pressed: Bool) -> Void in
            if (pressed) {
                timer = Timer.scheduledTimer(
                    timeInterval: RAPID_FIRE_INTERVAL,
                    target: self,
                    selector: #selector(JoyController.rapidFire),
                    userInfo: trigger,
                    repeats: true)
            } else {
                timer?.invalidate() // 停止
            }
            self.JoySet(0, trigger, pressed)  // すぐに反応するように、初回は手動で発火
        }
    }


    // 連射関数 呼ばれるたびに、指定トリガを反転させる
    //
    @objc func rapidFire(sender:Timer) {
        let button = sender.userInfo as! UInt8
        
        self.JoySet(0, button, (self.joydata & button) == 0)
    }
    
    // Closure: Put Box
    func buttonPutBox() -> GCControllerButtonValueChangedHandler {
        return {(_ button: GCControllerButtonInput, _ value: Float, _ pressed: Bool) -> Void in
            debugLog("Button C pressed", category: .input)
        }
    }
    
    // Closure: Reset Scene
    func buttonResetScene() -> GCControllerButtonValueChangedHandler {
        return {(_ button: GCControllerButtonInput, _ value: Float, _ pressed: Bool) -> Void in
            debugLog("Button D pressed", category: .input)
        }
    }
}
