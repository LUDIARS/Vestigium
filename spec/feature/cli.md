# CLI と読み取り部分 (C++)

`<logsDir>/<service>/YYYY-MM-DD.jsonl` ([DESIGN.md §2](../../DESIGN.md)) を読む `vestigium` コマンドと、その中身のライブラリ `vestigium_reader`。以前の TS 版 (`npx vestigium` と `@ludiars/vestigium/reader`) を置き換えた。

ログを書く C++ の部品は Portus の `portus/vestigium.hpp` (`VestigiumSink`) が持つ。このリポには作らない。

## コマンド

| コマンド | 動き |
| --- | --- |
| `tail <service> [-n 50]` | 当日のファイルの末尾を出し、1 秒ごとに追記を出す。UTC の日付が変わると次のファイルへ移る。Ctrl+C で終了コード 0 |
| `list` | サービスの一覧と、最新のファイルの最後の行の時刻 |
| `recent <service> [-n 200] [--level error,warn]` | 直近の行を古い順に出す。日別ファイルごとに末尾 256 KiB まで |
| `search <service>... --pattern <regex> [-n 200]` | 各サービスの直近 5,000 行の `msg` を JavaScript の正規表現 (大文字と小文字を区別しない) で探し、`ts` の順に出す |
| `sweep [--retention 14] [--dry-run]` | 保持日数を過ぎた日別ファイル (`.jsonl`、`.jsonl.gz`) を消す。0 で何もしない。当日のファイルは消さない |

置き場所は `--logs-dir`、`VESTIGIUM_LOGS_DIR`、`<cwd>/logs` の順。1 行の形は `<ISO 時刻> <LEVEL> <service> [<channel>] <msg> <ctx>` で、`channel` が `app` のときは省く。出力は UTF-8 と LF。

終了コードは、成功が 0、使い方の誤りが 2、それ以外の失敗が 1。

引数は `cpp/src/cli/arguments.cpp`、各コマンドは `cpp/src/cli/commands.cpp` が受け持つ。

## TS 版から変えた動き

同じ入力なら標準出力・標準エラー・終了コードは、消した TS 版と同じ。次だけが違う。

- **`list`**: サービス名になれないディレクトリを飛ばす。TS 版は、VictoriaLogs への書き出し役が作る `.vestigium-victorialogs/` に当たると `invalid service code` で止まり、一覧が出ない。
- **`sweep`**: 消せなかったファイルを `removed` に数えず `kept` に数え、標準エラーに理由を出して終了コード 1 にする。TS 版は消したことにする。
- **`tail`**: 1 回の読み取りの境目が文字の途中に当たっても化けない。出力できない行 (`ts` が日時の範囲外) の後ろの行を、次の追記を待たずに出す。
- **`search`**: 1 件の `msg` に 1 億ステップを超える時間、または 800 万件を超える途中の状態が要るパターンは、待ち続けずに失敗させる。パターンは 4,096 文字まで。
- **`search`**: 同じ名前のグループを 2 回使うパターン (`(?<n>a)|(?<n>b)` など) は、常に `Duplicate capture group name` で失敗させる。TS 版は Node の版で変わり、Node 22 は同じく失敗、Node 24 は別々の選択肢にある重複を受け付ける。
- 入れ子が 512 段を超える行は読み飛ばす。
- ファイルの読み取りに失敗したときの文面は、Node の文ではなく OS のエラー番号を出す。

## 検索の正規表現

JavaScript の `new RegExp(pattern, "i")` と同じ構文と結果になる照合を、`cpp/src/regex/` に持つ。入口は `vestigium/regex.hpp` の `Regex`。

- `syntax.cpp`: パターンを構文木に読み取る。誤りは V8 と同じ文面で返す。
- `compiler.cpp`: 構文木を命令列に変える。
- `matcher.cpp`: 命令列をバックトラックで照合する。途中の状態は自前のスタックに置き、ステップ数と量に上限を持つ。
- `fold.cpp`: 大文字と小文字の対応表。Node 22 の `toUpperCase` から作った。

`std::regex` は後読みと名前付きグループが無く、長い `msg` でスタックがあふれるため使わない。

## ビルド

VS 2026 と CMake 4.2 以上。Portus と Lorica、OpenSSL の置き場所は [README の sink の手順](../../README.md#victorialogs-への書き出し) と同じ。Portus は `portus/text.hpp` と `JsonLoneSurrogate` を持つ版 (2026-12-23 の main、`19a7c02` で確認) が要る。sink だけをビルドするときは、これより古い Portus のままでよい。

```powershell
cmake -S cpp -B .local/cli-build -G "Visual Studio 18 2026" -A x64 -DPORTUS_SOURCE_DIR="$env:ARS_ROOT/Portus/cpp" -DCMAKE_PREFIX_PATH="$env:ARS_ROOT/.toolchains/lorica-7972dea;C:/Program Files/OpenSSL-Win64"
cmake --build .local/cli-build --config Release
ctest --test-dir .local/cli-build -C Release --output-on-failure
```

Ninja では `cpp/` で `cmake --preset <名前>`、`cmake --build --preset <名前>`、`ctest --preset <名前>` の順に使う。Portus と Lorica の場所は上と同じ `-D` で渡す。

- `ninja-dev`: 手元の開発用 (Debug)。
- `verify`: 警告をすべてエラーにする。CI の Clang、MSVC、clang-cl はこれを使う。
- `asan-ubsan`: `verify` に ASan と UBSan を足す。Clang では符号なし整数の桁あふれと、値が変わる暗黙の変換も調べる。
- `fuzz`: libFuzzer のプログラムも作る (Linux の Clang)。使い方は下の「テスト」にある。

標準、警告、sanitizer の設定は `cpp/cmake/LudiarsCxxBaseline.cmake` にある。AIFormat の `cpp/` の同期コピーなので、このリポジトリでは書き換えない。標準ライブラリの hardening は Lorica が全 target に付けるので、`LUDIARS_CXX_HARDENING` は使わない。

## テスト

- `cpp/tests/reader_test.cpp`: 行の読み取り、置き場所、直近の行、検索、正規表現、追従、掃除、引数。
- TS 版との比較は、TS 版があった `6b33ade` の `cpp/tests/compat/compare-cli.mjs` で行った。

壊れた入力のテストは `cpp/fuzz/` に置く。クラッシュ、仕様に無い例外、下の約束を破った結果を失敗とする。

- `cpp/fuzz/log_reader/fuzz_log_record.cpp`: ログの行。受け付けた行は、正しい UTF-8 の 1 行として表示できる。
- `cpp/fuzz/regex/fuzz_regex.cpp`: 1 行目を正規表現、残りを本文とする。投げてよい例外は、`RegexError` と、ステップ数か量の上限の `std::runtime_error` だけ。
- `cpp/fuzz/vestigium/fuzz_batch.cpp`: [VictoriaLogs への書き出し](./victorialogs-sink.md) の行の変換。

それぞれの `corpus/` の入力は、`cpp/fuzz/replay_main.cpp` が CTest の `fuzz_corpus_*` として毎回流す。クラッシュした入力を見つけたら、そこへ足す。

長く流すときは `fuzz` の preset でビルドする。正規表現は組み合わせで遅くなるので、入力を短くする。書き出しの契約ログは要らないので、置き場所を無効にする。

```sh
VESTIGIUM_LOGS_DIR=/dev/null .local/fuzz/fuzz/vestigium_fuzz_regex -max_len=24 -max_total_time=60 <作業用ディレクトリ> cpp/fuzz/regex/corpus
```
