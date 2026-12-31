# MPX68K for iOS 外部 TestFlight 用の書き出し

[送信済みビルド](IOS_HANDOFF.md#送信済みのビルド) と [App Store Connect の一覧](https://appstoreconnect.apple.com/teams/d9618ff6-36ae-4a9c-b46a-c8bcc74e63c0/apps/6848495903/testflight/ios) を照合し、未使用の番号を選ぶ。ビルド 8〜10 にはディスクが入っていない。ビルド 11 以降は 3 枚を同梱し、「ディスク一覧から選択…」で起動する（[同梱ディスク](../tools/bundled-disks/README.md)）。ビルド 4・7 のテスト内容や審査メモにあった「TANK DUEL を試す」の手順は使わない。

## 署名環境がある Mac で IPA を書き出す

環境変数 `BUILD_NUMBER` に新しい番号を設定してから実行する。既存のアーカイブと書き出し先は再利用しない。

```sh
(
    set -eu
    : "${BUILD_NUMBER:?未使用のビルド番号を指定してください}"
    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
    base="build/MPX68K-iOS-$BUILD_NUMBER"
    if [ -e "$base-external" ] || [ -L "$base-external" ]; then
        echo "書き出し先が既にあります" >&2
        exit 1
    fi
    sh tools/release/archive_ios.sh "$BUILD_NUMBER"
    xcodebuild -exportArchive -archivePath "$base.xcarchive" \
        -exportPath "$base-external" \
        -exportOptionsPlist tools/release/TestFlightExternalExport.plist \
        -allowProvisioningUpdates
)
```

外部用の設定は `destination = export`、`testFlightInternalTestingOnly = false` で、ビルド番号を維持してローカルに書き出す。内部専用の `TestFlightInternalOnly.plist` を指定すると直ちにアップロードされる。

## クラウドの Astra Ultra への検証引き継ぎ

- [開発引き継ぎ](IOS_HANDOFF.md) の Debug / Release と起動・入力・復帰の確認に加え、`make -C tests/core`、`make -C tests/sc55`、`sh tests/romsetup/run-host-tests.sh` を実行する。Swift の ROM テストには macOS が必要。
- GVRAM 高速クリア後の表示復帰、SC-55 の発音とパネル表示、IPL-ROM の受信上限・許諾辞退・既存ファイル保護を確認する。初回起動では内蔵フォントを選択し、利用できる起動ディスクを手動で取り込む。実行できない項目は未確認と記録する。
- 配布前に署名、バージョン、プライバシーマニフェスト、ライセンス文書、同梱の 3 枚以外に ROM・ディスクの混入がないことを確認する。アップロード、審査提出、テスターへの通知は書き出しと別に行う。
