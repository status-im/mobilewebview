import fs from 'node:fs';
const [inp, out] = process.argv.slice(2);
const lines = fs.readFileSync(inp, 'utf8').split('\n').filter(Boolean).map((s) => {
  let href = ''; try { href = new URL(s).href; } catch {}
  return Buffer.from(s, 'utf16le').toString('base64') + '\t' + href;
});
fs.writeFileSync(out, lines.join('\n') + '\n');
