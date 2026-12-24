# Vestigium / dev-process

Vestigium 自体は **常駐 service ではなくライブラリ**。 「dev server を起動」 概念は
無い。 サービス側に組込んでもらう前提。

ただし以下のケースで standalone 起動する:

## 1. CLI を試す

[CLI の仕様](spec/feature/cli.md#ビルド) の手順でビルドする。

```powershell
.local/cli-build/Release/vestigium.exe list
.local/cli-build/Release/vestigium.exe tail <service> -n 50
```

## 2. テスト

```bash
npm test        # vitest run (TS の SDK)
npm run typecheck
ctest --test-dir .local/cli-build -C Release --output-on-failure    # C++
# TS 版と C++ 版の CLI に同じ入力を渡して比べる (Node 22.18 以上。npm install は要らない)
node cpp/tests/compat/compare-cli.mjs .local/cli-build/Release/vestigium.exe
```

## 3. サービスに組込む

各 service の起動部 (例: Cernere `src/server.ts`) で:

```ts
import { install } from '@ludiars/vestigium';

const vestigium = install({ serviceCode: 'cernere', captureConsole: true });

process.on('SIGTERM', async () => {
  await vestigium.shutdown();
});
```

## 4. Concordia 連携確認

1. Vestigium が吐いたログ dir を `Concordia/catalog/services.yaml` の
   `log_path` に書く
2. Concordia を再起動 (`npm run dev`)
3. Concordia の `/api/v1/services/<code>/logs/recent` で取得できることを確認
4. AI session で MCP tool `vestigium_tail` が動くことを確認

## ログ自分自身

ライブラリの警告は stderr に出す。C++ sink の走査診断は stderr と
[宛先ごとの診断 JSONL](spec/feature/victorialogs-sink.md#再開とローテーション) に記録する。
