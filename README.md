# Vestigium (Vg)

> LUDIARS サービス横断のログ収集ライブラリ。 各サービスに組込んで JSONL ファイルに
> ログを吐き、 Concordia (統合 monitor) が file-tail で拾ってエラーをタスク化、
> AI エージェントは MCP 越しに必要な service のログを引ける。

- npm: `@ludiars/vestigium`
- standalone CLI (C++): `vestigium tail <service>`
- ファイル仕様 / 詳細: [DESIGN.md](./DESIGN.md)

## 構成

```
service A ──┐
service B ──┼──► <logsDir>/<code>/<YYYY-MM-DD>.jsonl
service C ──┘                  │
                               ├──► Concordia file-tail → error-detector → error_tasks
                               └──► AI エージェント (Concordia 同梱 MCP server)
```

## 使い方 (service 側)

```ts
import { install } from '@ludiars/vestigium';
import pino from 'pino';

const vestigium = install({
  serviceCode: 'cernere',
  retentionDays: 14,
  captureConsole: true,   // console.log/error を hook
  pinoTransport: true,    // pino logger を一緒に流す
});

// pino 例
const logger = pino({}, vestigium.pinoDestination);
logger.info({ req_id: 'abc' }, 'boot complete');

// シャットダウン
await vestigium.shutdown();
```

低レベル API:

```ts
import { createWriter, sweep } from '@ludiars/vestigium';

const w = createWriter({ serviceCode: 'cernere' });
// SECURITY: ctx は as-is で JSONL に保存される. API key / token / PII
// (email / user id / 個人情報) / payment 情報 / request body の生データ
// 等は ctx に絶対に入れない. 必要なら呼び出し側で redact してから渡す.
w.write({ level: 'info', msg: 'hi', ctx: { trace_id: 'xyz' } });
await w.close();

sweep({ retentionDays: 7 }); // 強制 sweep
```

> [!IMPORTANT]
> `ctx` には任意 JSON を入れられるが、 ライブラリ側で内容検査・redact は行わない。
> 機微情報 (API key / token / PII / payment / request body の生データ) は
> service 側で必ず redact してから渡すこと。

子プロセスの stdout/stderr を流す:

```ts
import { spawn } from 'node:child_process';
import { createWriter } from '@ludiars/vestigium';
import { redirectChild } from '@ludiars/vestigium/sdk';

const child = spawn('node', ['worker.js']);
const writer = createWriter({ serviceCode: 'cernere-worker' });
redirectChild(child, { writer });
```

## CLI

```bash
vestigium list                       # service 一覧
vestigium tail cernere -n 50         # 当日ログ追跡 (日付境界で auto-roll)
vestigium recent cernere --level error,warn
vestigium search cernere actio --pattern "ECONNRESET"
vestigium sweep --retention 14       # 古いログ削除
```

`vestigium` は C++ の実行ファイル。ビルドの方法と TS 版との違いは [CLI の仕様](./spec/feature/cli.md) を参照。
C++ から読むときは `vestigium_reader` (`vestigium/log_reader.hpp` ほか)、書くときは Portus の `portus/vestigium.hpp` を使う。

## Config

| Key | Default | 説明 |
|-----|---------|------|
| `serviceCode` | (必須) | dir 名。 `^[a-z0-9][a-z0-9_-]{0,63}$` |
| `logsDir` | `$VESTIGIUM_LOGS_DIR` or `<cwd>/logs` | 親 dir |
| `retentionDays` | `14` | 過ぎたら sweeper が削除。 `0` で無効 |
| `captureConsole` | `false` | `console.*` を hook |
| `pinoTransport` | `false` | pino destination を expose |
| `sweepIntervalMs` | `3600000` (1h) | 周期 sweep |

env `VESTIGIUM_LOGS_DIR` で global 上書き可。

## monitor 統合 (Concordia)

`Concordia/catalog/services.yaml` に `log_path` を追加すると Concordia は
file-tail でその dir を監視し、 既存の error_rules で error_tasks を作る。

```yaml
- code: cernere-backend-dev
  ...
  log_path: E:/Document/Ars/logs/cernere
```

MCP server は Concordia 同梱:

```jsonc
// .claude/mcp_servers.json
{
  "vestigium": {
    "command": "node",
    "args": ["E:/Document/Ars/Concordia/dist/mcp/vestigium-server.js"]
  }
}
```

提供 tool: `vestigium_list_services` / `vestigium_tail` /
`vestigium_search` / `vestigium_recent_errors`。

## VictoriaLogs への書き出し

サービスと Augur の JSONL を取り込む場合は Windows x64 用の `vestigium-sink.exe --url <origin> --logs-dir <path>` を使う。継続実行には `--watch` を指定する。設定、再送、Windows 用 VictoriaLogs の導入手順は [書き出し仕様](./spec/feature/victorialogs-sink.md) を参照。

Excubitor のビルド環境に Visual Studio 2026 の C++23 ツールチェーン、CMake 4.2 以上と Portus が使う OpenSSL 3 を用意する。Lorica 0.1 を CMake の `--install --prefix <prefix>` で配置し、`<prefix>` を Excubitor プロセスが継承する `CMAKE_PREFIX_PATH` に加える。`find_package(Lorica)` はこのプレフィックス配下の `LoricaConfig.cmake` を探す。OpenSSL が標準の検索場所にない場合は、そのインストール先も `CMAKE_PREFIX_PATH` に加える。

本社の拠点では、Lorica 0.1 (Lorica 7972dea) を `${ARS_ROOT}/.toolchains/lorica-7972dea` に、OpenSSL 3 を `C:/Program Files/OpenSSL-Win64` に置いている。Excubitor の `vestigium-sink` の build_command は、この 2 つを `-DCMAKE_PREFIX_PATH` で CMake に渡す。置き場所が違う拠点では catalog の値を合わせる。

Excubitor で運用する前に、Vestigium 本体 checkout（`${ARS_ROOT}/Vestigium`）で catalog と同じ構成をビルドする。

```powershell
cmake -S cpp -B .local/sink-build -G "Visual Studio 18 2026" -A x64 -DBUILD_TESTING=OFF -DPORTUS_SOURCE_DIR="$env:ARS_ROOT/Portus/cpp"
cmake --build .local/sink-build --config Release --target vestigium-sink
```

実行ファイルは `.local/sink-build/Release/vestigium-sink.exe` に作られる。OpenSSL を共有ライブラリとしてリンクした環境では、Excubitor の実行環境から対応する DLL を参照できるようにする。

## ライセンス

UNLICENSED (LUDIARS 内部)。
