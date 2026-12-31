# App Store への提出

App Store Connect のアプリ「MPX68K for iOS」（Apple ID 6848495903、Bundle ID `NANKIN.MPX68K-iOS`）に入れる内容の原稿。スクリーンショットは `build/app-store/`（git 管理外）に作る。

## 掲載情報

| 項目 | 内容 |
|---|---|
| バージョン / ビルド | 1.0 / 12 |
| 価格 | **無料**（WinX68k と fmgen の条件により、有料配布・アプリ内課金・広告は不可） |
| カテゴリ | ゲーム（第 2: ユーティリティ） |
| サブタイトル | X68000 エミュレータ |
| キーワード | `X68000,X68k,エミュレータ,レトロPC,レトロゲーム,FM音源,MIDI,ADPCM,パソコン,emulator,retro`（App Store Connect の残り表示は文字数で数える。他社の商標は入れない） |
| サポート URL | https://github.com/YosAwed/MPX68K-iOS/issues |
| マーケティング URL | https://github.com/YosAwed/MPX68K-iOS |
| プライバシーポリシー URL | https://github.com/YosAwed/MPX68K-iOS/blob/master/PRIVACY.md |
| App のプライバシー | データを収集しない |
| 輸出コンプライアンス | `ITSAppUsesNonExemptEncryption = NO`（質問は出ない） |
| 著作権 | 2026 Yoshiharu Dewa |

### 説明文（日本語）

```text
MPX68K は、1987 年に登場したパーソナルコンピュータ X68000 の iPhone / iPad 用エミュレータです。

すぐ遊べる自作ディスクを 3 枚同梱しています。
・HARBOR RAID：縦スクロールシューティング
・TANKDUEL：1 人でも、2 台の端末をつないでも遊べる戦車対戦ゲーム
・MIDITEST：SC-55 / MT-32 向けの MIDI 演奏デモ

主な機能
・フロッピー 2 台（.dim .xdf .2hd .d88 .hdm）とハードディスク（.hdf .hds）
・仮想パッド、X68000 配列のキーボード、タッチマウス
・ゲームコントローラとハードウェアキーボードに対応
・FM 音源と ADPCM、サウンドモニター
・CPU クロックと速度の切り替え
・iPhone Duo の姿勢に合わせた画面レイアウト

はじめに
起動には IPL-ROM が必要です。アプリには含まれていませんが、シャープが無償公開した IPL-ROM を、許諾条件を確認したうえでアプリからダウンロードできます。お持ちの ROM を「ファイル」から取り込むこともできます。

ROM やディスクイメージは、使用する権利のあるものだけをお使いください。

本アプリは個人が開発する無料のソフトウェアで、シャープ株式会社、ローランド株式会社とは関係ありません。X68000 はシャープ株式会社の製品です。
```

### 説明文（英語）

```text
MPX68K is an emulator of the X68000, a Japanese personal computer introduced in 1987, for iPhone and iPad.

Three original disks are included, so you can start right away:
- HARBOR RAID: a vertical-scrolling shooter
- TANKDUEL: a tank battle for one player, or two linked devices
- MIDITEST: a MIDI demo for the SC-55 / MT-32

Features
- Two floppy drives (.dim .xdf .2hd .d88 .hdm) and a hard disk (.hdf .hds)
- Virtual pad, X68000-layout keyboard, and touch mouse
- Game controllers and hardware keyboards
- FM sound and ADPCM, with a sound monitor
- Selectable CPU clock and speed
- Layouts that follow the posture of iPhone Duo

Getting started
An IPL-ROM is required and is not included. The app can download the IPL-ROM that Sharp released free of charge, after you review its license, or you can import your own from Files. The user interface is in Japanese.

Use only ROMs and disk images you have the right to use.

This is free software by an individual developer, not affiliated with Sharp Corporation or Roland Corporation. X68000 is a product of Sharp Corporation.
```

## 審査メモ

```text
MPX68K is a retro computer (PC) emulator for the Sharp X68000 (1987), submitted under guideline 4.7. It is free, with no ads, purchases, accounts, or data collection. No sign-in is needed.

How to test (the UI is in Japanese):
1. On first launch, tap "配布サイトから IPL-ROM を取得…" (Get the IPL-ROM), then "ダウンロード" (Download). Sharp released this ROM free of charge; the app shows its license. Tap "同意して保存" (Agree and save).
2. If asked for CGROM.DAT, tap "内蔵フォントで起動" (Start with the built-in font).
3. In "起動ディスクを選択してください" (Choose a boot disk), tap "ディスク一覧から選択…" (Choose from the disk list), then HARBOR RAID.xdf. The game starts in a few seconds and plays a demo by itself. Tap the game controller button to show the virtual pad.
4. To change disks, tap the disk button.
5. MIDITEST asks for a sound module first: tap the keyboard button at the left (on iPad in portrait, the keyboard icon below the screen), then press 1 or 2 on the X68000 keyboard. It is silent until a SoundFont is downloaded: disk button > "MIDI：…" > "内蔵 SC-55" or "内蔵 MT-32".

The three bundled disks (HARBOR RAID, TANKDUEL, MIDITEST) are original programs by the developer. Two of them boot with Halfling68k, an MIT-licensed open-source OS. Halfling68k is the only third-party software on the disks; no third-party games and no Human68k files are included or offered.

HTTP exception: retropc.net, where the IPL-ROM is published, does not offer it over HTTPS. The app uses HTTP for that one download and checks the ROM and license text against fixed SHA-256 digests.

Local network: used only when the user turns on the RS-232C link to play TANKDUEL between two devices.

Background audio: used only when the user turns on "continue in the background" in Settings, to keep the emulated machine's sound playing.
```

## 提出の手順

1. [外部配布用の手順](IOS_EXTERNAL_TESTFLIGHT.md)を 1 回だけ通して、アーカイブの作成と `TestFlightExternalExport.plist` での書き出しをする（`archive_ios.sh` は同じ番号のアーカイブがあると止まる）。内部専用の `TestFlightInternalOnly.plist` で送ったビルドはストアに出せない。
2. ビルドを App Store Connect に送信し、処理が終わったらバージョン 1.0 に選ぶ。
3. 上の掲載情報、スクリーンショット、年齢制限、App のプライバシー、審査メモを入れて「審査へ提出」。
4. `IOS_HANDOFF.md` の「送信済みのビルド」に追記する。
