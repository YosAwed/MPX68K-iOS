# MPX68K for iOS — 開発引き継ぎメモ

[内部 TestFlight](#内部-testflight) と [外部 TestFlight 用の書き出し](IOS_EXTERNAL_TESTFLIGHT.md) を参照。配布候補は `master` をベースにする。ブランチ状況と Mac 移行用のメモは 2026-10-26 時点。

詳細な経緯と設計は `docs/IOS_PORT_PLAN.md` を参照。このファイルは「新しい Mac で続きを始める」ための手順と現状のまとめ。

## 1. 新しい Mac でのセットアップ

```bash
git clone https://github.com/YosAwed/MPX68K-iOS.git
cd MPX68K-iOS
git remote add upstream https://github.com/YosAwed/MPX68K.git   # macOS 版
git fetch upstream
git switch master
python3 tools/generate_ios_project.py                           # iOS プロジェクトを再生成（差分が出なければ OK）
open "MPX68K iOS.xcodeproj"
```

- **Xcode**: ビルドは Xcode 27.1 以降を使う（iOS 27.0 SDK には iPhone Duo の
  `UIArrangementViewController`・`UIHingeInteraction` がなく、`GameViewController.swift` の
  「cannot find 'UIArrangementViewController' in scope」でビルドが止まる。
  2026-12-28 より前のソースは 27.0 でもビルドが通ってしまい、半開きでも全画面のままのアプリができる。
  アプリの `Info.plist` の `DTSDKName` で SDK のバージョンを確かめられる）。iPhone Duo（全画面表示・`UIArrangementViewController`・`UIHingeInteraction`）の確認には
  **Xcode 27.1 以降** と **iOS 27.1 以降のシミュレータランタイム** が必要。2026-12-17 の作業環境では `/Applications/Xcode.app` が 27.2、既定の SDK が 27.0 なので、
  コマンドラインでは `DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer` を付ける。ランタイムがなければ
  `xcodebuild -downloadPlatform iOS -buildVersion 27.1`（約 7.9 GB）で入れ、
  `xcrun simctl create "iPhone Duo" com.apple.CoreSimulator.SimDeviceType.iPhone-Duo com.apple.CoreSimulator.SimRuntime.iOS-27-1` で作る。
- **スキーム**: `MPX68K iOS`（iOS）。macOS 版は `X68000.xcodeproj` の `X68000 macOS`（事前に `c68k mac` のビルドが必要）。
- **ROM・ディスク** は初回に「配布サイトから IPL-ROM を取得…」で許諾条件を確認して保存し、「内蔵フォントで起動」を選べる。手元の ROM や起動ディスクはファイル選択で取り込む（置き場所は 6 章）。個人の ROM やディスクはリポジトリに追加しない。
  シミュレータに直接置く場合（アプリを一度インストールしてから）:
  ```bash
  C=$(xcrun simctl get_app_container <UDID> NANKIN.MPX68K-iOS data)
  mkdir -p "$C/Documents/MPX68K" && cp IPLROM.DAT CGROM.DAT Human302mod.XDF "$C/Documents/MPX68K/"
  ```
- **内蔵 MIDI 音源（任意）**: 同じ `Documents/MPX68K` に SC-55 の `sc55_*.bin` 5 本、または MT-32 の
  コントロール ROM と PCM ROM（ファイル名は自由。内容の SHA-1 で判定）を置くと、ディスクメニューの MIDI から
  「内蔵 SC-55 / 内蔵 MT-32 / 外部 MIDI」を切り替えられる。以前の版にあった `sim-media/install_to_simulator.sh` は
  リポジトリに無いので、上の `simctl get_app_container` の手順でコピーする。
- **テスト**: `make -C tests/core`（コア単体テスト）、`make -C tests/mt32`（MT-32 ブリッジ、ROM 不要）、
  `make -C tests/soundfont`（SoundFont シンセ、SoundFont 不要）。
  実 ROM での確認は `make -C tests/mt32 rom ROM_DIR=...`。iOS 用の自動テストはまだ無い。

## 2. リポジトリとブランチの状態

| ブランチ | 内容 | 状態 |
|---|---|---|
| `master` | iOS 版一式（iPhone Duo 対応、フルキーボード、CRT 演出、ディスクメニュー、内蔵 SC-55 / MT-32）、upstream MPX68K 4.5、速度メニュー、iPhone / iPad 向け README | PR #1〜#4 をマージ済み |
| `ios/cyberstick-hinge` | ジョイスティック 1 を CYBER STICK（アナログ）にでき、スロットルを iPhone Duo のヒンジの角度で動かす。確認用ディスク `tools/cyberstick-test`（`IOS_PORT_PLAN.md` の「CYBER STICK とヒンジのスロットル」） | `ios/module-lcd` から分岐。コアのテストは通る。Xcode のビルドと動作は未確認 |
| `ios/module-lcd` | ドライブベイに内蔵音源（SC-55 / MT-32）の液晶を出す。コアに液晶の状態を読む API を追加（`IOS_PORT_PLAN.md` の「ドライブベイの音源液晶」） | 2026-10-26 Mac mini で作成。C/C++ のテストと実 ROM での表示内容、Mac でのビルドと表示を確認済み |
| `ios/duo-posture` | iPhone Duo の姿勢別パネル（L 字のランプ列と下半分の切り替え、本の持ち方のドライブベイ）、HD BUSY・キーボード LED・画面枠の修正、この引き継ぎメモ | PR #5 で `master` にマージ済み。削除してよい |
| `ios/bootstrap`, `ios/phase1-target`, `ios/phase2-boot`, `ios/disk-menu`, `ios/mt32`, `ios/merge-upstream-4.5`, `ios/speed-menu`, `docs/ios-readme` | 過去の段階（すべて `master` に含まれる） | 削除してよい |
| `claude/distracted-gould-ab9344` | `.HDS` が起動しない件の調査メモ（docs のみ） | 中身は `ios/duo-posture` のこのファイルに取り込み済み。削除してよい |

- `origin` = YosAwed/MPX68K-iOS（private）、`upstream` = YosAwed/MPX68K（macOS 版、public）。
- GitHub Actions はリポジトリ設定で無効化済み（private の macOS ランナー課金を避けるため。workflow ファイル自体は upstream と共通なので残す）。
- upstream へ出した修正 PR: YosAwed/MPX68K#30（キー表・ジョイカード A/B・ログ無効化・swift-crypto 削除）はマージ済み。

## 3. 次にやること

1. `ios/module-lcd` を `master` へマージ。続けて `ios/cyberstick-hinge` を Xcode でビルドし、`sim-media/cyberstick.xdf`
   （`tools/cyberstick-test` でビルド）を起動して、ヒンジの姿勢でスロットルが変わることを確かめてマージ。
2. アップロード前に署名と送信済みのビルド番号を確認する。
3. 実機（iPhone Duo）でのみ確認できる項目:
   - ヒンジ連動の CRT 電源演出（閉じ 50° / 開き 70° のしきい値、速さ）
   - 姿勢変更のクロスフェード（シミュレータは開閉が段階的で確かめにくい）
   - タッチマウスの感度
   - 画面サイズ変更時の重さ（Debug ビルドは c68k 以外が最適化なしで重い。Release での体感も要確認。エミュレーションはメインスレッド）
4. 任意: キー配列・F キー等の macOS 側残課題（`IOS_PORT_PLAN.md` 参照。F キーは macOS 側で意図的に別処理なので対応不要）。

### 内部 TestFlight

Team `DQR9HH7KUY`、Bundle ID `NANKIN.MPX68K-iOS` は既存の設定を維持している。
Apple Developer 側は下記の配布署名でチームと App ID を確認した。App Store Connect には macOS 版（`NANKIN.X68000`）とは別のアプリ「MPX68K for iOS」（Apple ID 6848495903、SKU `awed-x68000-ios-v1`）として登録した。
初回アップロード後は [Bundle ID を変更できない](https://developer.apple.com/help/app-store-connect/reference/app-information/app-and-compliance-information)。
変更が必要なら `tools/generate_ios_project.py` の設定を更新し、プロジェクトを再生成する。

#### 送信済みのビルド

2026-12-31 時点。**次の送信はビルド番号 13 以降を使う**（送信済みの番号以下は App Store Connect に拒否される）。送信したらこの表に追記する。

| ビルド | 送信日 | 元のコミット | 配布範囲 |
|---|---|---|---|
| `1.0 (2)` | 2026-12-17 | `9f119dc` | 内部専用 |
| `1.0 (3)` | 2026-12-17 | `522039e` | 内部専用。IPL-ROM の取得と内蔵フォントの CGROM を追加 |
| `1.0 (4)` | 2026-12-18 | 不明（下記） | 外部グループ「MPX68K 外部テスト」に配布 |
| `1.0 (5)` | 2026-12-22 | `687ac47` | 内部専用 |
| `1.0 (6)` | 2026-12-22 | `687ac47` | 外部テストに使える設定で送信。外部には未配布 |
| `1.0 (7)` | 2026-12-22 | `bfdf054` | 外部グループ「MPX68K 外部テスト」に配布 |
| `1.0 (8)` | 2026-12-24 | `4003fb5` | 外部グループ「MPX68K 外部テスト」に配布（Musashi + 独自 SC-55 + Munt 維持、ライセンス表記を macOS 側に統一） |
| `1.0 (9)` | 2026-12-24 | `9345c6c` | 外部グループ「MPX68K 外部テスト」に配布（Musashi 実行ループ最適化・RAM/IPL 高速パス・Release ThinLTO / `-O2`） |
| `1.0 (10)` | 2026-12-25 | `ae151f3` | 外部グループ「MPX68K 外部テスト」に配布（GVRAM 高速クリア・SC-55 発音／液晶パネル修正・IPL-ROM 取得堅牢化・Musashi 未使用 setjmp 除去） |
| `1.0 (11)` | 2026-12-31 | `9fb4751` | App Store 提出用に送信（[APP_STORE.md](APP_STORE.md)）。自作ディスク 3 枚を同梱。審査待ちの間に取り下げ、12 に差し替え |
| `1.0 (12)` | 2026-12-31 | `07056bf` | App Store 提出用に送信。iPhone と横向きでもキーボードを表示、ROM が無いときのリセットのクラッシュを修正 |

- **ビルド 7 の外部配布。** 外部グループ「MPX68K 外部テスト」に追加して審査へ提出したところ、待ち時間なしで「テスト中」になった。起動ディスク選択画面の「TANK DUEL を試す」は PR #45 で `master` に入り、ビルド 7 から使える（ビルド 5・6 には無い）。テスト内容と審査メモはこの画面の手順で書いてあるので、画面を変えるときは文面も直す。iPhone 17 のシミュレータでは対戦開始まで確認した。実機、iPhone Duo、iPad と、IPL-ROM のアプリ内ダウンロードは未確認。
- **「TANK DUEL を試す」はビルド 7 の後に廃止した。** ディスクの同梱もやめたので、ビルド 8〜10 には入っていない。
- **ビルド 11 からディスクを 3 枚同梱する**（HARBOR RAID、MIDITEST、TANKDUEL）。初回起動時に `Documents/MPX68K` へコピーし、起動ディスクの選択画面の「ディスク一覧から選択…」とディスクメニューに出す。Human68k は入れず、Halfling68k で起動する（`tools/bundled-disks/README.md`）。審査メモには「IPL-ROM を取得 → 内蔵フォントで起動 → ディスク一覧から選択…」の手順を書く。
- **ビルド 4 のソースはリポジトリに無い。** 同じボタンはビルド 7 で作り直した。ビルド 4 は外部グループに残っている。
- 元のコミットは 2026-12-22 の履歴書き換え後のもの。ビルド 2・3・5・6 は書き換え前の履歴から作成しており、対応するコミットを載せている。
- 手元の `build/MPX68K-iOS-3.xcarchive` は 2026-12-22 に作り直したもので、番号が古いため送信は拒否された。12-17 に送信したビルド 3 とは別物。

#### 2026-12-17 の実機確認

- Xcode 27.2、`iphoneos27.2` で `build/MPX68K-iOS-2.xcarchive` を作成。開発署名の検証、実行ファイルと dSYM の UUID の一致、マニフェストとライセンス文書の同梱を確認した。同日、このアーカイブを内部テスト専用で App Store Connect に送信し、内部グループ「開発者」（自動配信あり、テスターは Account Holder のみ）で `1.0 (2)` がテスト中になった。以降の送信は上の「送信済みのビルド」を参照。
- 同じアーカイブを Xcode の Cloud Managed Apple Distribution で再署名し、`build/MPX68K-iOS-2-internal/MPX68K.ipa` に書き出した。署名検証に成功し、`TFInternalTestingOnly = true`、`get-task-allow = false`、App Store 用プロファイルのアプリ ID とマニフェストを照合した。再度ローカルに書き出す場合は、同じディレクトリの `ExportOptions.plist`（`destination = export`）と新しい出力先を使う。
- このアーカイブの `MPX68K.app` で iPhone Duo の `1.0 (1)` を上書き更新。内側画面の上段に Human68k のデスクトップ、下段にトラックパッドと左右ボタンが表示された。更新前後の ROM・ディスク等 45 件はファイル名一覧が一致した。内容の照合はしていない。
- 実機で内側を撮影するときは `xcrun devicectl device info displays --device <UDID>` で `active: true` の `uniqueId` を調べ、`device capture screenshot` の `--display-unique-id` に指定する。既定の外側画面は消灯時に黒く写る。

#### クラウドの Astra Ultra への引き継ぎ

- iOS 27.1 以降の SDK で Debug / Release をビルドし、コアのテストも実施する。初回の ROM 選択、FDD / HDD の起動、入力、回転、音声と復帰を確認する。ROM とディスクは同梱せず、利用できる実機や正規のテストデータがない項目は未確認とする。
- 再作成が必要な場合は署名環境がある Mac で次のように実行する。引数は未使用のビルド番号で、プロジェクトの既定値は書き換えない。アーカイブを上書きせず、Apple への送信も行わない。

```sh
sh tools/release/archive_ios.sh 11
```

- `build/MPX68K-iOS-<番号>.xcarchive` の署名、同梱文書、プライバシーマニフェストと ROM・ディスク候補の有無をスクリプトで確認する。Organizer で Validate App を行い、Privacy Report も確認する。
- 設定保存、ファイル情報の参照、MIDI の時間計算を `PrivacyInfo.xcprivacy` に申告している。非免除暗号化は、現状の SHA-1 / SHA-256 がデータ照合用で、RS-232C が TLS なしの TCP を使うことを踏まえ `ITSAppUsesNonExemptEncryption = NO` とした。依存ライブラリや通信方式の変更時に再確認する。
- 第三者への配布前に、同梱した通知文書に加えて、配布ビルドに対応するソースの提供方法と各ライセンス条件との整合性を確認する。

#### 送信時

送信の指示があるときだけ、Organizer の Distribute App で [TestFlight Internal Only](https://developer.apple.com/help/app-store-connect/test-a-beta-version/add-internal-testers/) を選ぶ。
CLI の場合は `xcodebuild -exportArchive` の `-exportOptionsPlist` に `tools/release/TestFlightInternalOnly.plist` を指定すると **その場でアップロードされる**。
この設定はビルド番号を維持し、シンボルを送信する。内部専用ビルドを外部テストやストア公開には転用できない。外部用の IPA は [書き出し手順](IOS_EXTERNAL_TESTFLIGHT.md) に従って作成する。
最初は自分だけの内部グループに手動で追加し、端末の重要なディスクイメージは事前にバックアップする。

### iPhone Duo 実機でのテスト

```bash
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer   # iOS 27.1 以降の SDK が入った Xcode
sh tools/check_ios_build_env.sh iphoneos
xcodebuild -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Release -destination 'generic/platform=iOS' -allowProvisioningUpdates build
xcrun devicectl list devices
xcrun devicectl device install app --device <実機の Identifier> <DerivedData>/Build/Products/Release-iphoneos/MPX68K.app
```

- **`devicectl` には名前ではなく Identifier を渡す。** 一覧にはシミュレータも出て、「iPhone Duo」という名前はシミュレータの方に当たる
  （`The simulator must be booted to use this capability.` で失敗する）。実機の機種名は「iPhone」とだけ出る（iOS 27.3.1）。
  `--json-output` で `reality` が `physical`、`productType` が `iPhone19,4` のものが実機の Duo。
- 上書きインストールなら ROM とディスクイメージは残る。アプリを削除すると消える。
- **折り目のコードが動いているかは、ゆっくり閉じて約 50° で CRT の電源が切れる演出が出るかで分かる。**
- **半開きでも全画面のままのとき**（2026-12-28 に発生）: まず `DTSDKName` を確かめる。27.1 以降の SDK なのに分かれず、CRT の演出も出ないときは、
  Mac の Xcode を終了し、Duo を Mac から外して再起動し、つながないままホーム画面から開くと直った。
  直前に、別の場所にあった Xcode 27.0 から Duo でアプリを実行していた。4 章のシミュレータの癖（Xcode 27.0 のツール）と似ているが、
  実機での原因は確かめていない。

### iPad 実機でのテスト

iPhone Duo が手元にない間は iPad で代用できる（`TARGETED_DEVICE_FAMILY` = iPhone / iPad）。折りたたみ・ヒンジ関係以外は確認できる。

```bash
xcrun devicectl list devices
xcodebuild -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Release -destination 'id=<iPad の UDID>' -allowProvisioningUpdates build
xcrun devicectl device install app --device <UDID> <DerivedData>/Build/Products/Release-iphoneos/MPX68K.app
```

ROM・ディスク・内蔵音源 ROM は「ファイル」アプリの「このiPad内」→「MPX68K for iOS」→「MPX68K」に置く（Finder のデバイス画面の「ファイル」タブからも可）。
SC-55 は `sc55_rom1.bin` `sc55_rom2.bin` `sc55_waverom1.bin` `sc55_waverom2.bin` `sc55_waverom3.bin` の 5 つ、MT-32 / CM-32L は内容で判別。起動時に読むので置いたらアプリを再起動。MIDI の切り替えはディスクボタンのメニュー。

## 4. 開発上の注意（旧 Mac で分かったこと）

- **`X68000.xcodeproj` は iOS のために手で編集しない。** iOS プロジェクトは生成物。upstream マージ後は `python3 tools/generate_ios_project.py` を再実行。
  新しい iOS 専用ファイルを足したら、スクリプトの `IOS_SOURCES` に追加する。
- **共有コード（`X68000 Shared/`）の変更は macOS の動作を変えない形に**（`#if os(iOS)` / `TARGET_OS_OSX` 等）。upstream にも出せる修正は PR にする。
  `keyboard.c` / `winx68k.cpp` など古いソースは UTF-8 ではないので、バイト列として編集する。
- **SCSI イメージ（`.HDS`）**: `~/Downloads/900MSCSIHDD.HDS`（配布 zip の中身そのまま）は「Human.sys が壊れています」で止まるが、
  **イメージ側の問題で、エミュレータの不具合ではない**（2026-10-26 調査）。ルートディレクトリと FAT1 には HUMAN.SYS
  （クラスタ 2〜5、58496 バイト）と COMMAND.X（6〜7）があるのに、データ領域（ファイル先頭から `0x45400`〜`0x5D400`）が全部ゼロで、
  FAT2 も更新されていない。実機でも同じエラーになる状態。SCSI のトレースでは READCAP 512 バイト/ブロック、FAT → ルート →
  `lba=554 imgOff=0x45400` と正しい位置を読んでいる。起動できるのは macOS 版で手を入れて保存した `~/Documents/X68IPLCG/900MHDD.HDS`
  （上のファイルと 1570 か所違う）で、iOS でも Human68k 3.02 が CONFIG.SYS のドライバを組み込んでプロンプトまで起動する。
  フロッピーから起動した Human68k には SCSI ドライバが組み込まれないので、C: は「ドライブ名が無効です」になる（想定どおり）。
- **`scsi.c` のログ**（`-DMPX68K_ENABLE_RUNTIME_FILE_LOGS=1` でビルド）は、出力先が macOS 用の分岐（`MPX68K_HAVE_IOKIT_USB`）の
  中にあるため、iOS ではそのままでは出ない（調べるときは一時的に分岐を外す）。
- **iPhone Duo シミュレータ（Xcode 27.1 の Device Hub）の癖**:
  - 半開きの姿勢では、どのアプリでも内側ディスプレイの上半分をシステムがぼかす（アプリの不具合ではない）。
  - 姿勢変更直後は数秒間ぼかした静止画が出る（アプリの再描画待ち）。
  - 開閉は段階的でヒンジ角度が途中の値を取らないため、CRT 演出は画面左上の「CRT」ボタン、ヒンジの角度
    （CYBER STICK のスロットル）は「HINGE」スライダーで確かめる。どちらも Debug ビルドをシミュレータで動かしたときだけ出る
    （`#if DEBUG && targetEnvironment(simulator)`。実機では Debug ビルドでも出ない）。
    3 本指タップと ⌘ ショートカット（⌘⇧P）は Device Hub から届かない。
  - `simctl` からアプリを起動するとバックグラウンドのままのことがある（Device Hub でタップして前面へ）。
  - 画面の取得は `xcrun simctl io <UDID> screenshot --display=<UUID>`（`simctl io <UDID> enumerate` で 2007×2853=内側、1398×2034=外側）。
  - 姿勢（閉・L 字・本の持ち方・全開）は Device Hub の GUI でしか変えられない。`simctl` には開閉の操作がなく、
    `devicectl device orientation` も縦横の向きだけ。
  - Claude Code の iOS シミュレータ操作ツールは、2026-10-26（Xcode 27.1 27A9275）の時点で iPhone Duo に接続でき、
    外側・内側どちらのディスプレイもタップと撮影ができた（そのとき表示中のディスプレイが対象。入力の反映は少し遅れる）。
    以前は接続できなかった。
  - ランプの点灯のような短い変化は、`xcrun simctl io <UDID> recordVideo --display=<UUID>` で録画して確かめる
    （`simctl io screenshot` の連写では間に合わない）。
  - Xcode 27.1 の `simctl` を使うと、シミュレータのサービスが 27.1 版に置き換わり、起動中の他のシミュレータは止まる。
  - Xcode 27.0 のツール（`xcode-select` が 27.0 を指しているときの `simctl`、27.0 の Device Hub）が動いている間に起動した
    iPhone Duo は、ヒンジの角度は届くのに折り目の領域（`reservedRegions(kind: .division)`）が空のままで、姿勢ボタンで
    半開きにしても全画面になる。27.1 の `simctl` で `shutdown` → `boot` し直すと直る（2026-10-27）。
  - 姿勢を変えた後、`simctl io screenshot` は古い画面を返し続けることがある。Claude Code の iOS シミュレータ操作ツールの
    スクリーンショットは正しかった。
- **閉じた状態での上下逆さの縦向き**は iOS がアプリを回さない（OS の仕様とみて現状維持）。
- 旧リポジトリ `X68iOS-master` の `CGROM_DAT.c` / `IPLROM_DAT.c` には ROM ダンプが入っているので公開しないこと（MPX68K-iOS では空の定義になっている）。

## 5. 主要ファイル

| ファイル | 役割 |
|---|---|
| `X68000 iOS/GameViewController.swift` | 入れ物。レイアウト（arrangement）、入力モード、ディスクメニュー、ROM/起動ディスク、ヒンジ、キーボード入力 |
| `X68000 iOS/ScreenLayout.swift` | 画面（SKView＋モニター枠＋CRT 演出）と操作パネル |
| `X68000 iOS/TouchMouseController.swift` | トラックパッド風マウス |
| `X68000 iOS/VirtualPadView.swift` | 仮想パッド（JOY/KEY） |
| `X68000 iOS/X68KeyboardView.swift` | X68000 フルキーボード |
| `X68000 iOS/DuoPanels.swift` | iPhone Duo の姿勢別パネル（ランプ列、ドライブベイ、下半分の切り替え） |
| `X68000 iOS/SoundMonitorView.swift` | 下半分のサウンドモニター（OPM 8ch と ADPCM、MMDSP 風。内蔵音源に MIDI が来ている間は MT-32 の 9 パート / SC-55 の 16 パート） |
| `X68000 iOS/DiskLibraryViewController.swift` | ディスク一覧シート |
| `X68000 iOS/RS232CLink.swift` | RS-232C の対戦ケーブル（2 台の相互接続。`IOS_PORT_PLAN.md` の「RS-232C の対戦ケーブル」） |
| `X68000 iOS/iOSKeyMap.swift` | ハードウェアキーボードの変換 |
| `X68000 iOS/SceneDelegate.swift`, `AppDelegate.swift`, `Info.plist` | UIScene ライフサイクル・設定 |
| `tools/generate_ios_project.py` | iOS プロジェクト生成 |

## 6. Mac を移るときに手で持っていくもの（2026-10-26 時点）

コードとこのメモはすべて origin に push 済み。git に入らない（入れてはいけない）ものは手で持っていく。
いま作業している Mac での置き場所:

| 種類 | 置き場所 |
|---|---|
| ROM | `~/Documents/X68IPLCG/` の `IPLROM.DAT` `CGROM.DAT`（macOS 版の SCSI 用に `SCSIEXROM.DAT`、ほか `IPLROMCO.DAT` `SCSIINROM*.DAT`）。`~/Documents/MPX68K/` にも `IPLROM.DAT` `CGROM.DAT` `SRAM.DAT` |
| 起動ディスク | `~/Downloads/Human302mod.XDF`（Human68k 3.02） |
| SCSI HDD | `~/Documents/X68IPLCG/900MHDD.HDS`（起動できる方、約 900 MB）。`~/Downloads/900MSCSIHDD.HDS` は壊れているので持っていかなくてよい |
| SASI HDD | `~/Downloads/HDD-MDX.HDF`（約 40 MB、MXDRV・MusTool 入り。MXDRV にはメモリ 12 MB の `SRAM.DAT` が要る（下記）） |
| テスト用 | `~/Documents/crtmodetest.xdf`（`tools/crt-mode-test/` からも作れる） |
| SC-55 | `~/Downloads/Roland SC-55 v1.21/sc55_*.bin`（5 本） |

Mac mini 側では次の順に用意する:

1. 1 章の手順で clone して `ios/duo-posture` に切り替える（PR #5 がマージされていれば `master`）。
2. Xcode 27.1 と iOS 27.1 シミュレータランタイムを入れ、iPhone Duo シミュレータを作る（1 章の「Xcode」）。
3. `MPX68K iOS` スキームをビルドしてシミュレータに入れ、上の ROM・ディスクを `Documents/MPX68K` にコピーする（1 章の「ROM・ディスク」）。
4. 動作の確かめ方は 4 章の「iPhone Duo シミュレータの癖」と `IOS_PORT_PLAN.md` の「iPhone Duo の姿勢別レイアウト」の動作確認を参照。

`SRAM.DAT` のメモリ容量は、実機と同じく SWITCH.X で書き換えるまで 1 MB で、その状態では `HDD-MDX.HDF` の MXDRV が
「メモリが不足しています」で常駐しない。アプリを止めてから `SRAM.DAT` の $08〜$0B（バイトスワップで `C0 00 00 00`）を
書き換えて 12 MB にしておく。
