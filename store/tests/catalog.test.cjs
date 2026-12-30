const { test } = require('node:test');
const assert = require('node:assert/strict');
const { catalogFromSnapshot, buildStoreSnapshot } = require('../bridge/catalog.cjs');
const origin = 'http://127.0.0.1:8844';
const pkg = (path, title_id, pkg_type = 'base', has_icon = true) => ({
  path, title_id, pkg_type, has_icon, title_name: 'Same title', app_version: '1.00',
  file_size: 100, can_install: true });
const snapshot = packages => ({ version: 1, drives: [
  { id: 'nas', path: 'smb:/nas' }, { id: 'usb1', path: '/mnt/usb1' },
  { id: 'usb10', path: '/mnt/usb10' }], packages });

test('same names with different IDs remain separate; artless DLC inherits title artwork', () => {
  const input = snapshot([pkg('smb:/nas/base.pkg', 'PPSA00001'),
    pkg('smb:/nas/dlc.pkg', 'PPSA00001', 'dlc', false),
    pkg('smb:/nas/other.pkg', 'PPSA00002')]);
  const before = JSON.stringify(input);
  const result = buildStoreSnapshot(input, origin);
  assert.equal(catalogFromSnapshot(input, origin).games.length, 2);
  assert.equal(result.packageSelections.length, 3);
  assert.equal(result.editor.products.length, 3);
  assert.equal(result.editor.products.find(p => p.kind === 'dlc').coverUrl,
    result.editor.products.find(p => p.id === result.packageSelections.find(s =>
      s.gameId === result.packageSelections.find(s => s.kind === 'dlc').gameId &&
      s.kind === 'base').storeProductId).coverUrl);
  assert.equal(JSON.stringify(input), before);
  assert.ok(!JSON.stringify(result.visual).includes('smb:/'));
  assert.ok(!JSON.stringify(result.editor).includes('smb:/'));
});

test('identity and representative art survive scan order changes', () => {
  const rows = [pkg('smb:/nas/b.pkg', 'PPSA00001'), pkg('smb:/nas/a.pkg', 'PPSA00001')];
  assert.deepEqual(buildStoreSnapshot(snapshot(rows), origin).visual,
    buildStoreSnapshot(snapshot([...rows].reverse()), origin).visual);
});

test('same title on separate sources remains separate; source matching respects boundaries', () => {
  const result = catalogFromSnapshot(snapshot([pkg('/mnt/usb1/a.pkg', 'CUSA00001'),
    pkg('/mnt/usb10/a.pkg', 'CUSA00001')]), origin);
  assert.equal(result.games.length, 2);
  assert.deepEqual([...result.privateRegistry.packages.values()].map(p => p.sourceId), ['usb1', 'usb10']);
});

test('blocked packages retain backend eligibility; unknown packages are explicitly skipped', () => {
  const result = catalogFromSnapshot(snapshot([
    { ...pkg('smb:/nas/a.pkg', 'PPSA00001'), can_install: false, install_disabled_reason: 'Already installed' },
    pkg('smb:/nas/other.pkg', '', 'unknown')]), origin);
  assert.equal([...result.privateRegistry.packages.values()][0].canInstall, false);
  assert.equal(result.skipped.length, 1);
});

test('missing art uses existing placeholder; duplicate identities and empty catalogs fail explicitly', () => {
  const row = pkg('smb:/nas/a.pkg', 'PPSA00001', 'base', false);
  const result = buildStoreSnapshot(snapshot([row]), origin);
  assert.match(result.editor.products[0].coverUrl, /kfc-placeholder-v1.png$/);
  assert.throws(() => buildStoreSnapshot(snapshot([row, row]), origin), /Duplicate/);
  assert.throws(() => buildStoreSnapshot(snapshot([]), origin), /No Store packages/);
  assert.throws(() => catalogFromSnapshot(snapshot([row]), 'http://user:pass@host'), /origin/);
});

test('pagination retains products beyond 30 tiles', () => {
  const rows = Array.from({ length: 65 }, (_, i) => pkg(`smb:/nas/${i}.pkg`, `PPSA${String(i).padStart(5, '0')}`));
  const result = buildStoreSnapshot(snapshot(rows), origin);
  assert.equal(result.editor.products.length, 65);
  assert.equal(result.packageSelections.length, 65);
  assert.equal(result.visual.categoryPages.flatMap(p => p.products).length, 65);
});
