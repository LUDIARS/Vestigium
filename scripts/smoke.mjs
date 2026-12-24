// E2E smoke: SDK で書く → 書かれた JSONL を読む → sweep。 読む側の CLI は C++ (cpp/)。
import { install, sweep, createWriter, parseRecord, resolveDayFile } from '../dist/index.js';
import { rmSync, existsSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';

const logsDir = path.join(tmpdir(), 'vestigium-smoke-' + Date.now());

function step(name) { console.log(`\n## ${name}`); }

function records(serviceCode) {
  const file = resolveDayFile(logsDir, serviceCode);
  return readFileSync(file, 'utf8').split('\n').filter(Boolean).map((line) => parseRecord(line));
}

step('1) install() + console hook');
const v = install({
  serviceCode: 'cernere',
  logsDir,
  captureConsole: true,
  retentionDays: 1,
});
v.writer.write({ level: 'info', msg: 'boot complete', ctx: { trace_id: 'abc' } });
v.writer.write({ level: 'error', msg: 'oh no' });
console.warn('routed-via-console-hook');
await v.shutdown();
console.log(records('cernere').map((r) => `${r.level} ${r.msg}`));

step('2) createWriter()');
const w2 = createWriter({ serviceCode: 'actio', logsDir });
w2.write({ level: 'info', msg: 'connection refused' });
await w2.close();
console.log(records('actio').map((r) => `${r.level} ${r.msg}`));

step('3) sweep dry-run');
console.log(sweep({ logsDir, retentionDays: 0, dryRun: true }));

step('4) cleanup');
if (existsSync(logsDir)) rmSync(logsDir, { recursive: true, force: true });
console.log('done.');
