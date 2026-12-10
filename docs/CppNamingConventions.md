# C++の命名規則

`engine/`、`application/`、プロジェクト直下の自作C++に適用する。名前だけで宣言の種類が分かり、呼び出し元で処理・単位・対象を読み取れるようにする。

| 種類 | 形式 | 例 |
| --- | --- | --- |
| クラス、構造体、列挙型、型エイリアス | `PascalCase` | `Device`、`RailLockOnFrameInput` |
| 関数、メンバー関数 | `PascalCase` | `LoadModelWithAssimp`、`MakeRotateZMatrix4x4` |
| 引数、ローカル変数、データ構造のフィールド | `camelCase` | `scanCode`、`deltaTimeSeconds` |
| クラスの内部状態 | `camelCase_` | `keyboard_`、`elapsedTimeSeconds_` |
| 単独の固定定数 | `k` + `PascalCase` | `kDrawCapacity`、`kArcLifetimeSeconds` |
| 列挙子 | `PascalCase` | `RailRunResultAction::Restart` |
| プリプロセッサ定数 | `UPPER_SNAKE_CASE` | `GE3_COMBAT_MARK_DRAW_CAPACITY` |
| C++ソースとヘッダーのファイル名 | `PascalCase` | `DebugCamera.h`、`PipelineBuilder.cpp` |

処理を表す関数には動詞を使う。数値の取り違えが起こりやすい境界では `Seconds`、`Radians`、`Pixels` などの単位を付ける。特定の形式やサイズを持つ戻り値は、`Utf8ToUtf16` や `MakeRotateZMatrix3x3` のように、呼び出し元で判別できる名前にする。既知の略語は単語として扱う。たとえば `rtvDescriptorIncrementSize_` と `GetRtvDescriptorIncrementSize` を対応させる。

機能単位で公開されている既存の定数群は、`RailKillBoost::TotalSeconds` のように所属と名前を組み合わせて読める表記を使う。SDKのオーバーライド名、`WinMain` と `main.cpp`、アセットの保存キー、シェーダーのエントリーポイント、ビルドやデータ生成で参照する識別子は、各インターフェースの表記を使う。たとえば武器名の保存キー `weaponId` は、アセットとローダーの双方で共通にする。

ファイルを改名するときは、Git上のパス、`#include`、`.vcxproj`、`.vcxproj.filters` の大文字小文字を一致させる。識別子の改名では、宣言と定義に加え、利用箇所と既存テストの参照も確認する。
