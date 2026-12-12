import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const webDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const outDir = path.resolve(process.argv[2] ?? path.join(webDir, 'dist'));
const manifest = JSON.parse(fs.readFileSync(path.join(webDir, 'package.json'), 'utf8'));

function resolvePackage(name, fromDir) {
  let dir = fromDir;
  for (;;) {
    const candidate = path.join(dir, 'node_modules', name);
    if (fs.existsSync(path.join(candidate, 'package.json'))) return candidate;
    const parent = path.dirname(dir);
    if (parent === dir || parent.length < webDir.length) return null;
    dir = parent;
  }
}

function licenseOf(pkg) {
  if (typeof pkg.license === 'string') return pkg.license;
  if (pkg.license && typeof pkg.license.type === 'string') return pkg.license.type;
  if (Array.isArray(pkg.licenses)) return pkg.licenses.map((l) => l.type ?? String(l)).join(' OR ');
  return 'UNKNOWN';
}

function licenseText(dir) {
  const files = fs.readdirSync(dir).filter((f) => /^(licen[sc]e|copying|notice)/i.test(f));
  files.sort();
  return files
    .filter((f) => fs.statSync(path.join(dir, f)).isFile())
    .map((f) => fs.readFileSync(path.join(dir, f), 'utf8').trim())
    .join('\n\n');
}

const seen = new Map();
const queue = Object.keys(manifest.dependencies ?? {}).map((name) => ({ name, from: webDir }));
const missing = [];
while (queue.length > 0) {
  const { name, from } = queue.shift();
  const dir = resolvePackage(name, from);
  if (!dir) {
    missing.push(name);
    continue;
  }
  const real = fs.realpathSync(dir);
  if (seen.has(real)) continue;
  const pkg = JSON.parse(fs.readFileSync(path.join(dir, 'package.json'), 'utf8'));
  seen.set(real, { name: pkg.name ?? name, version: pkg.version ?? '?', license: licenseOf(pkg), text: licenseText(dir) });
  for (const dep of Object.keys(pkg.dependencies ?? {})) queue.push({ name: dep, from: dir });
}

if (seen.size === 0 || missing.length > 0) {
  console.error(`write-licenses: ${seen.size} packages found, unresolved: ${missing.join(', ') || 'none'}. Run npm ci first.`);
  process.exit(1);
}

const entries = [...seen.values()].sort((a, b) => a.name.localeCompare(b.name) || a.version.localeCompare(b.version));
const rule = '='.repeat(72);
const body = entries
  .map((e) => `${rule}\n${e.name} ${e.version}\nLicense: ${e.license}\n${rule}\n\n${e.text || '(no licence file shipped with this package)'}\n`)
  .join('\n');
const header = `Third-party libraries bundled in the FO4IDE web UI (${entries.length} packages).\n\n`;
fs.mkdirSync(outDir, { recursive: true });
fs.writeFileSync(path.join(outDir, 'THIRD_PARTY_LICENSES.txt'), header + body, 'utf8');
console.log(`write-licenses: ${entries.length} packages -> ${path.join(outDir, 'THIRD_PARTY_LICENSES.txt')}`);
