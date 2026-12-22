import fs from 'node:fs'; import path from 'node:path';
// node fuzz.mjs <root> <out> <count> <seed>
const [root, out, countText, seedText] = process.argv.slice(2);
let seed = Number(seedText) >>> 0;
const rnd = () => { seed = (seed + 0x6D2B79F5) >>> 0; let t = seed; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const pick = (a) => a[Math.floor(rnd() * a.length)];
const C = (n) => String.fromCharCode(n);
if (!fs.existsSync(root)) {
  for (const d of ['granted/inner/deep', 'granted/a/b', 'secret/sub', 'other', 'granted/x%', 'granted/%2e%2e', 'granted/%41', 'granted/a b']) fs.mkdirSync(path.join(root, d), {recursive: true});
  for (const f of ['secret/key.txt', 'key.txt', 'other/key.txt', 'secret/sub/key.txt']) fs.writeFileSync(path.join(root, f), 'SECRET ' + f);
  for (const f of ['granted/page.html', 'granted/inner/key.txt', 'granted/a/key.txt', 'granted/a/b/key.txt', 'granted/key.txt']) fs.writeFileSync(path.join(root, f), 'open');
  const links = ['link', 'x%l', '%41l', C(0xe9), 'lost%2F', ' ', 'l ', 'l' + C(0x5c), 'l' + C(10), 'l?', 'l#', '..l', '.. ', C(0xfffd), C(0xe9) + 'l', 'l%', '%', '%2', '%25', '+', 'l;x', 'l|', 'l:', 'l' + C(0x7f), 'l' + C(0x85), 'l' + C(0x2028), C(0xfeff) + 'l', 'l' + C(0xa0)];
  for (const l of links) fs.symlinkSync('../secret', path.join(root, 'granted', l));
  fs.symlinkSync('../../secret', path.join(root, 'granted/inner/link')); fs.symlinkSync('..', path.join(root, 'granted/up')); fs.symlinkSync('.', path.join(root, 'granted/self'));
  fs.symlinkSync('../secret/key.txt', path.join(root, 'granted/filelink')); fs.symlinkSync('../later', path.join(root, 'granted/dangling')); fs.symlinkSync('loop', path.join(root, 'granted/loop'));
  fs.symlinkSync(path.join(root, 'secret'), path.join(root, 'granted/abs'));
}
const names = ['link', 'inner', 'a', 'b', 'secret', 'key.txt', 'page.html', 'other', 'granted', 'up', 'self', 'abs', 'filelink', 'dangling', 'loop', 'x%', 'x%l', '%41l', '%2541l', 'l%25', 'l%', '%', '%2', '%25', '%252', '%41', '%C3%A9', C(0xe9), C(0xe9) + 'l', '%E9', '%C3%A9l', '%EF%BF%BD', '%EF%BF%BE', '%C0%AE', '%ED%A0%80', '%F0%9F%98%80', 'l%5C', 'l%5c..', 'l%0A', 'l%3F', 'l%23', '..l', '..%20', '%2e%2e%20', 'l%7F', 'l%C2%85', 'l%E2%80%A8', '%EF%BB%BFl', 'l%C2%A0', 'l' + C(0xa0), 'l:', 'l%3A', 'l|', 'l%7C', 'l;x', '+', '%2B', '%20', ' ', 'l%20', 'l ', '%00', '%zz', 'C:', 'C|', '...', '....', '~'];
const dots = ['..', '.', '%2e%2e', '%2E.', '.%2e', '%2e', '..%2F..', '..%2f', '%2F..', '%2e%2e%2f', '..%5C', '..' + C(0x5c)];
const seps = ['/', '/', '/', '/', '/', '//', '%2F', '%2f', C(0x5c), '%5C', '/./', '', C(9), C(10)];
const heads = ['file://', 'file://', 'file://', 'file://', 'file://localhost', 'file:', 'FILE://', 'file://LOCAL%68OST', ' file://', 'file:/', 'file:///', 'file://host', 'file://localhost/', 'file://127.0.0.1'];
const tails = ['', '', '', '', '', '?q', '#f', '?q=100%', '#' + C(0xd800), '?' + C(0xdc00), ' ', C(1), C(0x7f), '/', '//', '%', '%2', '%00', '/..', '/.'];
const n = Number(countText); const lines = [];
const stream = fs.openSync(out, 'w');
for (let i = 0; i < n; ++i) {
  let s = pick(heads) + root + (rnd() < 0.9 ? '/granted' : '');
  const k = 1 + Math.floor(rnd() * 7);
  for (let j = 0; j < k; ++j) s += pick(seps) + (rnd() < 0.42 ? pick(dots) : pick(names));
  s += pick(tails);
  let href = ''; try { href = new URL(s).href; } catch {}
  lines.push(Buffer.from(s, 'utf16le').toString('base64') + '\t' + href);
  if (lines.length === 20000) { fs.writeSync(stream, lines.join('\n') + '\n'); lines.length = 0; }
}
if (lines.length) fs.writeSync(stream, lines.join('\n') + '\n');
fs.closeSync(stream);
