import XCTest

final class PickerUITests: XCTestCase {
    @MainActor
    func testIPLROM() { runPicker("IPLROM") }

    @MainActor
    func testXEIJROM() { runPicker("XEIJROM") }

    @MainActor
    private func runPicker(_ stem: String) {
        continueAfterFailure = false
        let fixture = XCUIApplication()
        fixture.launchArguments = [stem + ".DAT"]
        fixture.launch()
        let status = fixture.staticTexts["fixtureStatus"]
        XCTAssertTrue(status.waitForExistence(timeout: 40), "Fixture app did not launch")
        XCTAssertEqual(status.label, "Files ready: " + stem + ".DAT")
        print("UI: FixtureInbox has created " + stem + ".DAT in its own Files folder")

        let app = XCUIApplication(bundleIdentifier: "NANKIN.MPX68K-iOS")
        XCTAssertNotEqual(app.state, .notRunning, "simctl launch did not survive setup")
        app.activate()
        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 45))
        let title = app.staticTexts["ROM ファイルが必要です"]
        let choose = app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "ROM ファイルを選択")).firstMatch
        if !choose.waitForExistence(timeout: 35) {
            print(app.debugDescription.prefix(14000))
            XCTFail("Missing the initial ROM alert")
            return
        }
        XCTAssertTrue(title.exists || app.alerts["ROM ファイルが必要です"].exists)
        print("UI: ROM ファイルが必要です -> " + choose.label)
        choose.tap()
        Thread.sleep(forTimeInterval: 2)
        let service = XCUIApplication(bundleIdentifier: "com.apple.DocumentManagerService")
        let files = XCUIApplication(bundleIdentifier: "com.apple.DocumentsApp")
        func roots() -> [XCUIApplication] {
            var result = [app]
            if service.state == .runningForeground { result.append(service) }
            if files.state == .runningForeground { result.append(files) }
            return result
        }
        func dump(_ step: String) {
            print("UI: hierarchy " + step)
            for root in roots() { print(root.debugDescription.prefix(18000)) }
        }
        func find(_ labels: [String], prefix: Bool = false, buttons: Bool = false) -> XCUIElement? {
            let clauses = labels.map { item in
                NSPredicate(format: prefix ? "label BEGINSWITH[c] %@ OR identifier BEGINSWITH[c] %@" :
                                     "label ==[c] %@ OR identifier ==[c] %@", item, item)
            }
            let predicate = NSCompoundPredicate(orPredicateWithSubpredicates: clauses)
            for root in roots() {
                let items = buttons ? root.buttons : root.descendants(matching: .any)
                for item in items.matching(predicate).allElementsBoundByIndex {
                    if item.isHittable && item.isEnabled { return item }
                }
            }
            return nil
        }
        func tap(_ element: XCUIElement, _ step: String) {
            print("UI: tap \(step) | \(element.label) | \(element.identifier)")
            element.tap()
            Thread.sleep(forTimeInterval: 1.1)
        }
        let browse = ["Browse", "ブラウズ"]
        let locations = ["On My iPhone", "On My iPad", "On My iPhone Duo", "このiPhone内", "このiPad内"]
        let folder = ["FixtureInbox", "Fixture Inbox"]
        let sidebar = ["Show Sidebar", "Show sidebar", "Toggle Sidebar", "Sidebar", "サイドバーを表示", "Locations", "場所"]
        let boot = app.staticTexts["起動ディスクを選択してください"]
        var browsed = 0
        var locationTaps = 0
        var inboxTaps = 0
        var sidebarTaps = 0
        var selected = false
        dump("after opening the document picker")
        for step in 0..<17 {
            if let file = find([stem], prefix: true) {
                tap(file, "select " + stem + ".DAT")
                selected = true
                break
            }
            if let next = find(["Continue", "続ける"], buttons: true) {
                tap(next, "Files welcome")
            } else if inboxTaps < 2, let inbox = find(folder, prefix: true) {
                tap(inbox, "FixtureInbox")
                inboxTaps += 1
            } else if locationTaps < 2, let local = find(locations, prefix: true) {
                tap(local, "local Files")
                locationTaps += 1
            } else if browsed < 3, let browseButton = find(browse, buttons: true) ?? find(browse) {
                tap(browseButton, "Browse")
                browsed += 1
            } else if sidebarTaps < 2, let toggle = find(sidebar, buttons: true) {
                tap(toggle, "sidebar")
                sidebarTaps += 1
            } else if let back = find(["Back", "戻る", "Locations", "場所"], buttons: true) {
                tap(back, "back to Locations")
            } else {
                Thread.sleep(forTimeInterval: 1.5)
            }
            if step == 3 || step == 9 { dump("navigating Files step \(step)") }
        }
        guard selected else {
            dump("missing file")
            XCTFail("Could not select \(stem).DAT in the system Files picker")
            return
        }
        if !boot.exists, let open = find(["Open", "Choose", "Done", "開く", "選択", "完了"], buttons: true) {
            tap(open, "confirm selection")
        }
        let bootVisible = boot.waitForExistence(timeout: 16)
        dump("after selection")
        print("UI: post-ROM disk prompt visible = \(bootVisible)")
        XCTAssertFalse(app.staticTexts["ROM を取り込めませんでした"].exists)
        XCTAssertFalse(app.staticTexts["ROM ファイルエラー"].exists)
        XCTAssertFalse(choose.exists)
        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 10))
        Thread.sleep(forTimeInterval: 4)
        XCTAssertEqual(app.state, .runningForeground)
        print("UI: PASS " + stem + ".DAT -> MPX68K remained in foreground")
    }
}
