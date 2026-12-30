const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
const target = path.join(root, 'store/client/apps/kfc-store-ems/full-overlay.js');
const start = '// BEGIN SHARED V2 GEOMETRY';
const end = '// END SHARED V2 GEOMETRY';
const shared = fs.readFileSync(path.join(root, 'store/shared/native-layout-geometry.mjs'), 'utf8').replace(/^export /gm, '');
const text = fs.readFileSync(target, 'utf8');
const a = text.indexOf(start), b = text.indexOf(end, a);
if (a < 0 || b < 0) throw new Error('Shared geometry markers missing');
const next = text.slice(0, a) + start + '\n' + shared + end + text.slice(b + end.length);
if (process.argv.includes('--check')) {
  if (next !== text) throw new Error('Run node tools/sync_store_geometry.cjs before building');
} else fs.writeFileSync(target, next);
