require('node:child_process').execFileSync(process.execPath, [require('node:path').join(__dirname, 'sync_store_geometry.cjs'), '--check']);
const fs = require('node:fs');
const {defaultLayout, PREVIEW_SHELVES} = require('../store/backend/src/native-store-layout');
const {PLACEHOLDER_PNG} = require('../store/backend/src/store-placeholder');
const {projectCatalog} = require('../store/backend/src/store-ems-projection');
const template = projectCatalog([{id: 'template', title: 'PKG Manager', packages: []}],
  {origin: 'http://127.0.0.1:8844', shelfTitle: 'PKG Manager'});
const layout = JSON.stringify(defaultLayout());
const {seedDraft, previousSeedDraft} = require('../store/backend/src/native-store-layout-v2');
const original = require('../store/backend/src/native-store-original').originalPreset();
fs.writeFileSync(process.argv[2], '/* Generated Store slot defaults. */\nstatic const char store_default_layout[] = ' + JSON.stringify(layout) + ';\n' +
  'static const char store_original_v2[] = ' + JSON.stringify(JSON.stringify(original.layout)) + ';\n' +
  'static const char store_original_offsets[] = ' + JSON.stringify(JSON.stringify(original.offsets)) + ';\n' +
  'static const char store_default_v2[] = ' + JSON.stringify(JSON.stringify(seedDraft(defaultLayout()))) + ';\n' +
  'static const char store_previous_default_v2[] = ' + JSON.stringify(JSON.stringify(previousSeedDraft(defaultLayout()))) + ';\n' +
  'static const char store_preview_rules[] = ' + JSON.stringify(JSON.stringify(PREVIEW_SHELVES)) + ';\n' +
  'static const unsigned char store_placeholder_png[] = {' + [...PLACEHOLDER_PNG].join(',') + '};\n' +
  'static const char store_projection_template[] = ' + JSON.stringify(JSON.stringify(template)) + ';\n');
