# C++の命名規則

`engine/`、`application/`、`tools/`、プロジェクト直下の自作C++に適用する。名前だけで宣言の種類が分かり、呼び出し元で処理・単位・対象を読み取れるようにする。

| 種類 | 形式 | 例 |
| --- | --- | --- |
| クラス、構造体、列挙型、型エイリアス | `PascalCase` | `Device`、`RailLockOnFrameInput` |
| 関数、メンバー関数 | `PascalCase` | `LoadModelWithAssimp`、`MakeRotateZMatrix4x4` |
| 引数、ローカル変数、公開データ構造のフィールド | `camelCase` | `scanCode`、`deltaTimeSeconds` |
| クラスの内部状態 | `private` と `camelCase_` | `keyboard_`、`elapsedTimeSeconds_` |
| 固定定数、列挙子 | `k` + `PascalCase` | `kDrawCapacity`、`RailRunResultAction::kRestart` |
| 関数内・ファイルスコープの実行時 `static` 変数 | `s` + `PascalCase` | `sDragStartX`、`sHidden` |
| プリプロセッサ定数 | `UPPER_SNAKE_CASE` | `GE3_COMBAT_MARK_DRAW_CAPACITY` |
| C++ソースとヘッダーのファイル名 | `PascalCase` | `DebugCamera.h`、`PipelineBuilder.cpp` |

処理を表す関数には動詞を使う。数値の取り違えが起こりやすい境界では `Seconds`、`Radians`、`Pixels` などの単位を付ける。特定の形式やサイズを持つ戻り値は、`Utf8ToUtf16` や `MakeRotateZMatrix3x3` のように、呼び出し元で判別できる名前にする。既知の略語は単語として扱う。たとえば `rtvDescriptorIncrementSize_` と `GetRtvDescriptorIncrementSize` を対応させる。

`static constexpr` には固定定数の規則を適用する。関数呼び出しを越えて保持する `static const` の状態オブジェクトや実行時に評価する `static const` の値には `s` を使う。

自作コードの整数には、値の範囲と用途に合う型を選ぶ。符号付きの32ビット値には `std::int32_t`、符号なしの32ビット値には `std::uint32_t` を使う。要素数など標準ライブラリの型で表される値には `std::size_t` などを使う。`main` と `WinMain` のシグネチャ、`CommandLineToArgvW` の出力引数は言語とSDKの型指定に従う。

クラスでは内部状態を `private` にし、必要な操作を公開する。描画・エディタ間で共有するデータ項目は、`AppSceneResources::RenderBindings` のような公開データ構造にまとめられる。開き波括弧は宣言や制御文の行末に置く。通常のヘッダーには有効な `#pragma once` またはインクルードガードを置く。

SDKのオーバーライド名、C++の範囲 `for` が呼ぶ `begin`／`end`、標準コンテナのインターフェースを提供する `size`／`empty`、Dear ImGuiの外部シンボルは、それぞれの表記を使う。アセットの保存キー、シェーダーのエントリーポイント、ビルドやデータ生成で参照する識別子も、各インターフェースの表記を使う。たとえば武器名の保存キー `weaponId` は、アセットとローダーの双方で共通にする。

ファイルを改名するときは、Git上のパス、`#include`、`.vcxproj`、`.vcxproj.filters` の大文字小文字を一致させる。識別子の改名では、宣言と定義に加え、利用箇所と既存テストの参照も確認する。
