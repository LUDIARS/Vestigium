// TS 版と C++ 版の CLI に同じ入力を渡し、標準出力・標準エラー・終了コードを比べる。
// 使い方: node cpp/tests/compat/compare-cli.mjs <C++ の vestigium> [乱数の件数] [種]
// TS 版 (src/) を消すときに、このディレクトリも一緒に消す。
import { spawn, spawnSync } from 'node:child_process';
import { appendFileSync, cpSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import './ts-loader.mjs';

const [binary, rounds = '1500', seed = '1'] = process.argv.slice(2);
if (!binary) throw new Error('usage: compare-cli.mjs <vestigium executable> [rounds] [seed]');
const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../../..');
const cpp = [path.resolve(binary)];
const ts = [process.execPath, '--no-warnings', '--import', pathToFileURL(path.join(here, 'ts-loader.mjs')).href,
  path.join(repo, 'src/cli/vestigium.ts')];
const { search } = await import(pathToFileURL(path.join(repo, 'src/reader/recent.ts')).href);

const work = mkdtempSync(path.join(tmpdir(), 'vestigium-compat-'));
const DAY = 86_400_000;
const day = (offset = 0) => new Date(Date.now() + offset * DAY).toISOString().slice(0, 10);
let checks = 0;
let failures = 0;

function report(name, expected, actual) {
  checks++;
  if (JSON.stringify(expected) === JSON.stringify(actual)) return;
  failures++;
  if (failures <= 15) console.error(`NG ${name}\n  TS : ${JSON.stringify(expected)?.slice(0, 600)}\n  C++: ${JSON.stringify(actual)?.slice(0, 600)}`);
}

function run(command, args, cwd, env = {}) {
  const base = { ...process.env, ...env };
  if (!('VESTIGIUM_LOGS_DIR' in env)) delete base.VESTIGIUM_LOGS_DIR;
  const r = spawnSync(command[0], [...command.slice(1), ...args], { cwd, env: base, encoding: 'buffer', maxBuffer: 1 << 28 });
  return { status: r.status, out: r.stdout.toString('latin1'), err: r.stderr.toString('latin1') };
}

const row = (o) => JSON.stringify({ ts: 1779843000123, level: 'info', service: 'svc', channel: 'app', msg: 'm', ...o }) + '\n';

/** 同じ中身の置き場所を作る。 */
function fixture(root) {
  const put = (name, bytes) => {
    const file = path.join(root, name);
    mkdirSync(path.dirname(file), { recursive: true });
    writeFileSync(file, bytes);
  };
  const now = 1779843000000;
  put(`svc/${day()}.jsonl`, [
    row({ msg: 'boot complete', pid: 12, ctx: { req_id: 'abc', '10': 1, '2': [1.5, 1e21, -0, 1e-7], n: null } }),
    row({ ts: now + 1, level: 'error', channel: 'stderr', msg: 'ECONNRESET 接続が切れた\n  at x' }),
    'broken\n', '\n', '   \n', '[]\n', '{"ts":"1","service":"svc","msg":"x"}\n',
    row({ ts: now + 2.9, level: 'WARN', channel: 'other', msg: '😀 emoji', ctx: [] }).replace('\n', '\r\n'),
    row({ ts: -1, level: 'warn', msg: '', ctx: {} }),
    row({ ts: now + 4, level: 'fatal', channel: 'llm', msg: 'llm call', ctx: { evt: 'llm_call', cost_usd: 0.0081 } }),
    '{"ts":5,"service":"svc","msg":"lone \\ud83d","ctx":{"a":"\\udc00","__proto__":1,"a":2}}\n',
    '{"ts":253402300800000,"service":"svc","msg":"year 10000","level":"trace"}\n',
    Buffer.from([0x7b, 0x22, 0x74, 0x73, 0x22, 0x3a, 0x37, 0x2c, 0x22, 0x73, 0x65, 0x72, 0x76, 0x69, 0x63, 0x65, 0x22, 0x3a, 0x22, 0x61, 0x22,
      0x2c, 0x22, 0x6d, 0x73, 0x67, 0x22, 0x3a, 0x22, 0xff, 0xe3, 0x81, 0x22, 0x7d, 0x0a]),
    row({ ts: now + 9, msg: 'no newline at the end' }).trimEnd(),
  ].reduce((all, part) => Buffer.concat([all, Buffer.from(part)]), Buffer.alloc(0)));
  put(`svc/${day(-1)}.jsonl`, row({ ts: now - DAY, msg: 'yesterday' }) + row({ ts: now - DAY + 1, level: 'error', msg: 'yesterday failed' }));
  for (const old of [-13, -14, -15, -40]) put(`svc/${day(old)}.jsonl`, row({ ts: now + old * DAY, msg: `day ${old}` }));
  put(`svc/${day(-30)}.jsonl.gz`, 'gz');
  put('svc/2025-13-40.jsonl', '');
  put('svc/0000-01-01.jsonl', '');
  put('svc/notes.txt', 'x');
  put(`other/${day()}.jsonl`, row({ service: 'other', ts: now + 3, msg: 'econnreset again' }));
  // 256KB の窓の途中から始まるファイル
  put(`big/${day()}.jsonl`, Array.from({ length: 900 }, (_, i) => row({ service: 'big', ts: now + i, msg: `${i} ${'あ'.repeat(i % 300)}` })).join(''));
  put(`zero/${day()}.jsonl`, row({ service: 'zero', ts: 0 }));
  put(`infinite/${day()}.jsonl`, row({ service: 'infinite', ts: 1 }) + '{"ts":1e999,"service":"infinite","msg":"x"}\n' + row({ service: 'infinite', ts: 2 }));
  put(`nothing/${day()}.jsonl`, 'broken\n');
  mkdirSync(path.join(root, 'empty'));
  put('contracts.jsonl', '{}\n');
}

const commands = [
  [], ['help'], ['--help'], ['-h'], ['-h', 'list'], ['nope'], ['recent'], ['tail'], ['search'], ['search', '--pattern', 'x'],
  ['search', 'svc'], ['search', 'svc', '--pattern'], ['search', 'svc', '--pattern', ''],
  ['recent', 'svc'], ['recent', 'SVC'], ['recent', 'none'], ['recent', '../x'], ['recent', 'a.b'], ['recent', 'x'.repeat(65)],
  ['recent', 'big'], ['recent', 'big', '-n', '10000'], ['recent', 'empty'], ['recent', 'nothing'], ['recent', 'infinite'],
  ...['0', '1', '3', '2.5', 'abc', '0x3', '1e1', ' 4 ', 'Infinity', '-1', ''].map((n) => ['recent', 'svc', '-n', n]),
  ['recent', 'svc', '--n', '2'], ['recent', '-n', '2', 'svc'], ['recent', 'svc', '-n'],
  ...['error', 'error,warn', 'info', 'WARN', 'warn,', ' error', 'nope'].map((l) => ['recent', 'svc', '--level', l]),
  ['recent', 'svc', '--level'],
  ...['econnreset', '^boot', '接続.*\\n', 'YESTERDAY', '.', '^$', '\\bfailed\\b', '(?<=day )-1\\d', '😀', '[^\\x00-\\x7f]', '\\ud83d$'].map(
    (p) => ['search', 'svc', 'other', '--pattern', p]),
  ...['0', '2', '1.5', 'x', ' -2 ', 'Infinity'].map((n) => ['search', 'svc', 'big', '--pattern', '.', '-n', n]),
  ['search', 'svc', '../x', '--pattern', 'x'], ['search', 'none', '--pattern', 'x'],
  ...['(', ')', '[', '*', 'a**', 'a\\', '(?', '(?<a', '(?<1>a)', '(?<a>x)(?<a>y)', '(?<a>x)\\k<b>', '(?<a>x)\\k', 'a{2,1}', 'a{1}{2}', '{1}', '[b-a]', '^*', '(?<=a)*'].map(
    (p) => ['search', 'svc', '--pattern', p]),
  ['sweep', '--dry-run'], ['sweep', '--dry-run', 'x'], ['sweep', '--retention', '0'], ['sweep', '--retention', '10000000000'],
  ['sweep', '--retention', '1.5', '--dry-run'], ['sweep', '--retention', '40.5', '--dry-run'], ['sweep', '--retention', '0.5', '--dry-run'],
  ['sweep', '--retention', '-3', '--dry-run'], ['sweep', '--retention', 'x', '--dry-run'], ['sweep', '--retention', '39'], ['sweep'], ['sweep'],
];

function compareCommands() {
  const roots = { ts: path.join(work, 'ts', 'ログ'), cpp: path.join(work, 'cpp', 'ログ') };
  fixture(roots.ts);
  cpSync(roots.ts, roots.cpp, { recursive: true });
  const both = (args, options) => {
    const [a, b] = Object.entries({ ts, cpp }).map(([side, command]) => {
      const { extra = [], cwd = work, env } = options(roots[side], path.join(work, side));
      const result = run(command, [...args, ...extra], cwd, env);
      // 置き場所の名前だけをそろえる
      const text = (s) => s.replaceAll(Buffer.from(path.join(work, side)).toString('latin1'), '<work>');
      return { ...result, out: text(result.out), err: text(result.err) };
    });
    report(args.join(' ') || '(no arguments)', a, b);
  };
  const flag = (root) => ({ extra: ['--logs-dir', root] });
  for (const args of commands) both(args, flag);
  // list は期待する直しがあるので、状態ディレクトリの無い置き場所と ts が範囲外の行の無い置き場所でも比べる
  both(['list'], flag);
  for (const root of Object.values(roots)) rmSync(path.join(root, 'infinite'), { recursive: true });
  both(['list'], flag);
  both(['list'], (root) => ({ env: { VESTIGIUM_LOGS_DIR: root } }));
  both(['list'], (root) => ({ extra: ['--logs-dir', '\u3000 '], env: { VESTIGIUM_LOGS_DIR: root } }));
  both(['list'], (root) => ({ extra: ['--logs-dir', `${root}/../ログ//.`] }));
  both(['list'], (_, side) => ({ cwd: side }));
  both(['list'], (_, side) => ({ extra: ['--logs-dir', path.join(side, 'none')] }));
}

/** 意図して変えた動き。TS 版が今も以前の動きであることも確かめる。 */
function compareIntendedDifferences() {
  const root = path.join(work, 'state');
  mkdirSync(path.join(root, '.vestigium-victorialogs', 'key'), { recursive: true });
  mkdirSync(path.join(root, 'svc'));
  const old = run(ts, ['list', '--logs-dir', root], work);
  const now = run(cpp, ['list', '--logs-dir', root], work);
  report('TS の list は書き出し役の状態ディレクトリで失敗する', [1, true], [old.status, old.err.includes('.vestigium-victorialogs')]);
  report('C++ の list は状態ディレクトリを飛ばす', [0, true], [now.status, now.out.includes(`  ${'svc'.padEnd(28)} last=(no entries)\n`)]);
}

// 乱数 (mulberry32)。同じ種なら同じ入力になる
let state = Number(seed) >>> 0;
function random() {
  state = (state + 0x6d2b79f5) >>> 0;
  let t = Math.imul(state ^ (state >>> 15), 1 | state);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const pick = (list) => list[Math.floor(random() * list.length)];
const many = (max, make) => Array.from({ length: Math.floor(random() * (max + 1)) }, make);

const units = ['a', 'b', 'A', 'B', 'c', '1', '0', '_', ' ', '-', 'é', 'É', 'ß', 'ſ', 'K', 'k', 'ÿ', 'Ÿ', 'ω', 'Ω', 'あ', 'ａ', 'Ａ', '😀', '\n', '\u2028', '\u00a0', 'ǆ', 'ǅ', 'Ǆ', '\u0001'];
function randomAtom(depth) {
  const kind = random();
  if (kind < 0.42 || depth <= 0) return pick([...units, 'a', 'b', 'a', 'b', 'x']);
  if (kind < 0.5) return '.';
  if (kind < 0.62) return pick(['\\d', '\\D', '\\w', '\\W', '\\s', '\\S', '\\b', '\\B', '^', '$', '\\n', '\\x41', '\\u0041', '\\u{1}', '\\x4', '\\cA', '\\c1', '\\0', '\\101', '\\8', '\\-', '\\/', '\\p', ']', '}', '{', '{,1}', '\\.']);
  if (kind < 0.72) {
    const item = () => pick([...units, 'a-c', 'A-C', '0-9', 'à-þ', '\\d', '\\W', '\\s-z', '\\b', '-', '\\]', '\\c1', '\\1', '^', '\\u3042', 'あ-ん', '\\S']);
    return `[${pick(['', '', '^'])}${many(4, item).join('')}]`;
  }
  if (kind < 0.8) return pick(['\\1', '\\2', '\\k<n>', '\\1', '\\3', '\\12']);
  const open = pick(['(', '(', '(', '(?:', '(?:', '(?=', '(?!', '(?<=', '(?<!', '(?<n>']);
  return `${open}${randomPattern(depth - 1)})`;
}
function randomPattern(depth) {
  const sequence = () => many(4, () => randomAtom(depth) + (random() < 0.35 ? pick(['*', '+', '?', '*?', '+?', '??', '{2}', '{0,2}', '{1,}', '{1,2}?', '{0}', '{1']) : '')).join('');
  return Array.from({ length: random() < 0.25 ? 2 : 1 }, sequence).join('|');
}

/** 正規表現: 乱数で作ったパターンを同じログに当て、TS の search と同じ行・同じ失敗になるか。 */
function compareRandomPatterns(count) {
  const root = path.join(work, 'regex');
  mkdirSync(path.join(root, 'svc'), { recursive: true });
  const texts = ['', ...Array.from({ length: 160 }, () => many(9, () => pick(units)).join(''))];
  writeFileSync(path.join(root, 'svc', `${day()}.jsonl`), texts.map((msg, id) => row({ ts: id + 1, msg, ctx: { id } })).join(''));
  let valid = 0;
  for (let i = 0; i < count; i++) {
    const pattern = randomPattern(3);
    if (!pattern || pattern.startsWith('-') || pattern.includes('\0')) continue;
    let expected;
    try {
      expected = { ids: search({ serviceCodes: ['svc'], logsDir: root, pattern, limit: 1e6 }).map((r) => r.ctx.id).reverse(), err: '' };
      valid++;
    } catch (error) {
      expected = { ids: [], err: `[vestigium] ${error.message}\n` };
    }
    const result = run(cpp, ['search', 'svc', '--logs-dir', root, '-n', '1000000', '--pattern', pattern], work);
    const ids = [...result.out.matchAll(/ \{"id":(\d+)\}\n/g)].map((m) => Number(m[1]));
    report(`/${pattern}/i`, expected, { ids, err: Buffer.from(result.err, 'latin1').toString('utf8') });
  }
  return valid;
}

/** 行の読み取りと整形: 乱数で作った行を recent に通し、出力がバイト単位で同じか。 */
function compareRandomRows(count) {
  const root = path.join(work, 'rows');
  mkdirSync(path.join(root, 'svc'), { recursive: true });
  const text = () => many(6, () => pick([...units, '\\"', '\\\\', '\\u0000', '\\ud83d', '\\ude00', '\\u001f', '\\/', '\u007f', '\\b', '\ufeff'])).join('').replaceAll('\n', '\\n').replaceAll('\u0001', '\\u0001');
  const value = (depth) => {
    const kind = random();
    if (kind < 0.35) return `"${text()}"`;
    if (kind < 0.65) return pick(['0', '-0', '1', '1.0', '1e3', '1E+2', '123456789012345678901', '0.1', '1e-7', '5e-324', '1.7976931348623157e308', '1e999', '-1.5', '4.35', '01', '.5', '9007199254740993']);
    if (kind < 0.75 || depth <= 0) return pick(['null', 'true', 'false', 'nul', '']);
    if (kind < 0.87) return `[${many(3, () => value(depth - 1)).join(pick([',', ', ', ',', ',,']))}]`;
    return `{${many(4, () => `"${pick(['a', 'b', '1', '10', '01', '-1', 'a', 'ts', '4294967294', '4294967295', text()])}":${value(depth - 1)}`).join(',')}}`;
  };
  const line = () => {
    const fields = [`"ts":${pick(['1', '1779843000123', '-62198755200000', '1.99', '-0.5', '8.64e15', '"1"', value(1)])}`,
      `"service":${pick(['"svc"', '"svc"', '"svc"', `"${text()}"`, value(1)])}`, `"msg":${pick([`"${text()}"`, `"${text()}"`, value(2)])}`];
    if (random() < 0.6) fields.push(`"level":${pick(['"warn"', '"error"', '"x"', '1'])}`);
    if (random() < 0.6) fields.push(`"channel":${pick(['"stdout"', '"llm"', '"app"', '"x"'])}`);
    if (random() < 0.8) fields.push(`"ctx":${value(3)}`);
    if (random() < 0.1) fields.push(`"msg":"again"`);
    return pick(['', '', ' ', '\ufeff', '\u3000']) + `{${fields.join(pick([',', ' , ']))}}` + pick(['', '', '\r', ' ', 'x']);
  };
  const file = path.join(root, 'svc', `${day()}.jsonl`);
  for (let i = 0; i < count; i++) {
    writeFileSync(file, Array.from({ length: 150 }, line).join('\n') + '\n');
    const args = ['recent', 'svc', '--logs-dir', root, '-n', '1000'];
    report(`random rows ${i}`, run(ts, args, work), run(cpp, args, work));
  }
}

/** tail: 両方を同時に動かし、追記・途中で切れた行・切り詰めのあとの出力が同じか。 */
async function compareTail() {
  const outputs = await Promise.all([ts, cpp].map(async (command, side) => {
    const root = path.join(work, `tail${side}`);
    fixture(root);
    const file = path.join(root, 'svc', `${day()}.jsonl`);
    const child = spawn(command[0], [...command.slice(1), 'tail', 'svc', '-n', '4', '--logs-dir', root]);
    const seen = { out: '', err: '' };
    child.stdout.on('data', (chunk) => { seen.out += chunk; });
    child.stderr.on('data', (chunk) => { seen.err += chunk; });
    const closed = new Promise((resolve) => child.on('close', (status) => resolve(status)));
    const pause = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
    await pause(2500);
    appendFileSync(file, `\n${row({ msg: 'first' })}${row({ msg: 'second' })}${row({ msg: 'half' }).slice(0, 30)}`);
    await pause(2500);
    appendFileSync(file, row({ msg: 'half' }).slice(30) + 'broken\n' + row({ msg: 'third' }));
    await pause(2500);
    writeFileSync(file, row({ msg: 'cut' }));
    await pause(2500);
    child.kill('SIGINT');
    return { ...seen, status: await closed };
  }));
  report('tail', outputs[0], outputs[1]);
  report('tail prints every appended row', 5, outputs[1].out.split('\n').filter((l) => / (first|second|half|third|cut)$/.test(l)).length);
}

try {
  const count = Number(rounds);
  const tail = compareTail();
  await tail;
  compareCommands();
  compareIntendedDifferences();
  const valid = compareRandomPatterns(count);
  compareRandomRows(Math.ceil(count / 50));
  console.log(`checks=${checks} failures=${failures} (random patterns=${count}, valid=${valid}, seed=${seed})`);
  process.exitCode = failures === 0 ? 0 : 1;
} finally {
  if (readdirSync(work).length > 0) rmSync(work, { recursive: true, force: true });
}
