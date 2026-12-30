'use strict';

// Executable contract for the native port, not a companion server.
const { createHash } = require('node:crypto');
const { storeProjection, nativeV1Snapshot } = require('../backend/src/store-projection');
const { defaultLayout, productsForEditor } = require('../backend/src/native-store-layout');

function identity(role, value) {
  return createHash('sha256').update(JSON.stringify(['pkgmgr-store-v1', role, value]))
    .digest('hex').slice(0, 24);
}

function sourceFor(path, drives) {
  // Longest boundary-matching prefix; usb1 must not match usb10.
  return drives.filter(d => typeof d.path === 'string' && d.path &&
    (path === d.path || path.startsWith(d.path.replace(/\/$/, '') + '/')))
    .sort((a, b) => b.path.length - a.path.length)[0];
}

function catalogFromSnapshot(snapshot, origin) {
  if (snapshot?.version !== 1 || !Array.isArray(snapshot.packages) ||
      !Array.isArray(snapshot.drives)) throw new TypeError('Unsupported PKG Manager snapshot');
  const url = new URL(origin);
  if (!['http:', 'https:'].includes(url.protocol) || url.username || url.password ||
      url.pathname !== '/' || url.search || url.hash) throw new TypeError('Expected HTTP origin');
  const byTitle = new Map();
  const packages = new Map();
  const artwork = new Map();
  const skipped = [];
  for (const pkg of snapshot.packages) {
    if (!pkg || typeof pkg.path !== 'string' || !pkg.path || /[\u0000-\u001f]/.test(pkg.path))
      throw new TypeError('Package path is missing or invalid');
    if (packages.has(identity('package', pkg.path))) throw new Error('Duplicate package identity');
    if (!['base', 'update', 'dlc'].includes(pkg.pkg_type)) {
      skipped.push({ path: pkg.path, reason: 'unsupported-package-type' });
      continue;
    }
    // Never group different title IDs by their display names. Existing visual
    // card groups remain a separate browser preference and cannot change this.
    const source = sourceFor(pkg.path, snapshot.drives);
    const sourceId = source?.id || 'unresolved';
    const titleId = (pkg.title_id || '').trim().toUpperCase();
    const titleKey = JSON.stringify([source?.id || pkg.path,
      titleId && titleId !== 'UNKNOWN' ? titleId : pkg.path]);
    const id = identity('package', pkg.path);
    let title = byTitle.get(titleKey);
    if (!title) {
      title = { id: identity('title', titleKey), title: '', packages: [], candidates: [] };
      byTitle.set(titleKey, title);
    }
    const platform = /^PPSA/.test(pkg.title_id || '') ? 'PS5' :
      /^CUSA/.test(pkg.title_id || '') ? 'PS4' : undefined;
    title.packages.push({ id, title: (pkg.title_name || pkg.filename || 'Package').slice(0, 200),
      type: pkg.pkg_type, platform, version: pkg.app_version || '',
      titleId: pkg.title_id || '', contentId: pkg.content_id || '',
      sizeBytes: pkg.total_pkg_size || pkg.file_size || 0 });
    title.candidates.push({ pkg, id });
    packages.set(id, { path: pkg.path, sourceId, titleId: pkg.title_id || '',
      contentId: pkg.content_id || '', kind: pkg.pkg_type,
      // Advisory snapshot only: native queue must recheck before accepting.
      canInstall: pkg.can_install === true,
      disabledReason: pkg.install_disabled_reason || '' });
  }
  const priority = { base: 0, update: 1, dlc: 2 };
  const games = [...byTitle.values()].map(title => {
    title.candidates.sort((a, b) => priority[a.pkg.pkg_type] - priority[b.pkg.pkg_type] ||
      a.id.localeCompare(b.id));
    const primary = title.candidates[0];
    const image = title.candidates.find(item => item.pkg.has_icon === true);
    title.title = (primary.pkg.title_name || primary.pkg.filename || 'Package').slice(0, 200);
    if (image) {
      artwork.set(image.id, image.pkg.path);
      // The native icon resolver will map this opaque ID back to the scanner.
      // Do not put NAS paths or credentials into Store-executed visual data.
      title.coverUrl = new URL(`/api/art/pkgmgr-${image.id}.png`, url).href;
    }
    title.packages.sort((a, b) => a.id.localeCompare(b.id));
    delete title.candidates;
    return title;
  }).sort((a, b) => a.id.localeCompare(b.id));
  return { games, privateRegistry: { packages, artwork }, skipped };
}

function buildStoreSnapshot(snapshot, origin) {
  const catalog = catalogFromSnapshot(snapshot, origin);
  const projected = storeProjection(catalog.games, origin);
  const byProduct = new Map(projected.packageSelections.map(row => [row.storeProductId, row]));
  const byGame = new Map(catalog.games.map(game => [game.id, game]));
  for (const page of projected.storeSafe.categoryPages) for (const product of page.products) {
    const row = byProduct.get(product.id), game = byGame.get(row.gameId);
    const pkg = game.packages.find(item => item.id === row.packageId);
    Object.assign(product, {titleGroup: game.id, titleName: game.title,
      packageVersion: pkg.version, sizeBytes: pkg.sizeBytes});
  }
  const layout = defaultLayout();
  const visual = nativeV1Snapshot(projected.storeSafe, layout);
  if (!visual) throw new RangeError('Catalog exceeds native visual snapshot capacity');
  return { visual, editor: { layout, products: productsForEditor(projected.storeSafe) },
    packageSelections: projected.packageSelections,
    privateRegistry: catalog.privateRegistry, skipped: catalog.skipped };
}

module.exports = { identity, catalogFromSnapshot, buildStoreSnapshot };
