# Blue Engine · 日本語

Blue Engine は Error7E35 Studio が開発する Source エンジン基盤の実験的な近代化プロジェクトです。**既存の Source ゲームコード（`client.dll` / `server.dll`）のインターフェース仕様を保ったまま、その下のエンジン、レンダラー、物理、ランタイムを置き換えます。**

**アーキテクチャ境界** — `betest.exe` → `launcher.dll` → `Engine.dll` の三段構成。`Bridge.dll` が Source SDK のインターフェースをネイティブ Blue API に変換するため、ゲーム DLL はほぼそのまま動作します。
**エンジン層** — 独自 ECS ランタイムと tier0、bgfx レンダリング（DX11 / DX12 / OpenGL / Vulkan）、Jolt 物理（VPhysics-Jolt 経由）、NUMA 対応ジョブ ランタイム。
**状態** — 現在は Developer Beta 3（開発中）で、開発・テスト用途のみです。リポジトリにはゲーム アセットやビルド済みゲーム コンテンツは含まれません。ビルドには Source SDK Base 2013 Multiplayer ランタイムと Half-Life 2 アセットを利用者自身で用意する必要があります。

**Developer Beta 3 · 32300**

## Windows x64 のローカルセットアップ

利用権のある Steam インストールから、Source SDK Base 2013 Multiplayer（App ID `243750`）と Half-Life 2 を用意してください。SDK のバージョンとアーキテクチャは Blue Engine のビルドに合わせます。

1. Source SDK Base 2013 Multiplayer のローカルインストール先を開き、`bin` にある必要なランタイムファイルを Blue Engine の `Windows\bin` にコピーします。ディレクトリ構成を保ち、既存ファイルは上書きしません。SDK が `bin\x64` を使う場合はランチャーの DLL 検索パスを確認し、x86 と x64 の DLL を分けてください。
2. 同じ SDK のインストールルートから `platform` フォルダー全体を Blue Engine の `Windows\platform` にコピーします。`Windows\bin` と同じ階層に置き、サブフォルダーの構成を保ちます。
3. Half-Life 2 の `hl2` ディレクトリから必要なゲームリソースを `Windows\betest\custom\hl2\` にコピーします。`*_dir.vpk` と対応するすべての分割ファイルを同じ場所に置きます。個別ファイルは `materials`、`models`、`sound`、`maps` の階層を保ちます。他のゲームのマップには該当するインストールを使用してください。
4. Steam を起動し、`Windows` ディレクトリの `betest.exe` を実行します。DLL が見つからない場合はアーキテクチャと検索パスを確認してください。OpenAL などの追加依存関係は、対応するビルドまたは正規の配布元から入手します。

Steam からコピーしたファイルはローカルセットアップ用です。Blue Engine を配布する際は、それらを含めていないパッケージを使用してください。組み立て後の起動は未検証です。

## ソースからのビルド

Windows では Visual Studio 2022 で `everything.sln` を開き、`Release | x64` を選択します。BPC は独立した Qt プロジェクト生成ツールです。Apple Silicon 向け CMake プリセットは移植可能なエンジンコアを対象とします。グラフィックス実行環境の対応範囲はメイン README を参照してください。

## ライセンス

Blue Engine の独自コードは、商用利用に制限がある条件でソースを公開しています。Source SDK、Bridge のうち Valve の条項が適用される部分、およびその他の第三者コンポーネントにはそれぞれのライセンスが適用されます。原文が優先されます。

[メイン README](../../README.md) · [BPC ドキュメント](../../tools/bpc/README.md) · [プロジェクトのライセンス](../../LICENSE.txt) · [ライセンスの適用範囲](../../LICENSING.md) · [第三者の通知](../../THIRD_PARTY_NOTICES.md)
