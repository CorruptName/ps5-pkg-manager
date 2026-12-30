const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {buildStoreSnapshot} = require('../bridge/catalog.cjs');

function activate(safe, account, pickerFetch) {
  const context = vm.createContext({Promise, fetch: () => Promise.reject(new Error('Unexpected network call'))});
  if (pickerFetch) Object.assign(context,{setTimeout,clearTimeout,fetch:pickerFetch});
  if (account) context.__kfcStoreAccountStateV1 = account;
  for (const file of ['store-rnps-js-hook/adapter.js', 'kfc-store-ems/full-overlay.js'])
    vm.runInContext(fs.readFileSync(file === 'kfc-store-ems/full-overlay.js' && process.env.NATIVE_STORE_OVERLAY || path.join(__dirname, '../client/apps', file), 'utf8'), context);
  const adapter = context.__kfcStoreFetchAdapterV1, overlay = context.KfcFullOverlay;
  assert.equal(adapter.install(safe, {fallback: true, allowNativeLayoutV2: true}), true);
  if (pickerFetch) assert.ok(overlay.enablePicker("f".repeat(64)));
  assert.equal(overlay.installDraftFromAdapter(safe.categoryResponse.categoryId), true);
  const prepared = overlay.prepareLocalExperience();
  assert.ok(prepared);
  const cache = overlay.overlayExperience(prepared.template);
  assert.ok(cache, overlay.status().lastError);
  assert.equal(overlay.confirmViewsInExperience(cache), true);
  return {overlay, adapter, cache, context};
}

function snapshot() {
  const packages = Array.from({length: 37}, (_, i) => ({path: `/mnt/usb0/${i}.pkg`,
    title_id: i === 36 ? 'PPSA99999' : 'PPSA00001', title_name: 'Same display title',
    pkg_type: i === 0 || i === 36 ? 'base' : i === 1 ? 'update' : 'dlc',
    has_icon: i === 0, app_version: '1.20', file_size: 123456, can_install: true}));
  return buildStoreSnapshot({version: 1, drives: [{id: 'usb0', path: '/mnt/usb0'}], packages},
    'http://127.0.0.1:8844').visual;
}

test('game cards never expose the console ID in any account state', () => {
  const consoleId = '12345678-1234-4123-8123-123456789abc';
  for (const state of ['signed_in', 'signed_out', 'pending', 'error']) {
    const safe = snapshot();
    const {overlay, cache} = activate(safe, {state, consoleId});
    const card = overlay.syntheticView(cache.id, overlay.detailViewId(safe.categoryResponse.products[0].id));
    const rendered = JSON.stringify(card);
    assert.ok(!rendered.includes(consoleId), state);
    assert.ok(!rendered.includes('Console ID:'), state);
  }
});

test('title card selects only its own base, update and DLC; pagination and return retain art', () => {
  const safe = snapshot(), {overlay, adapter, cache} = activate(safe);
  const products = safe.categoryPages.flatMap(page => page.products);
  const base = products.find(p => p.packageKind === 'base' &&
    products.filter(q => q.titleGroup === p.titleGroup).length > 1);
  const category = overlay.packageCategoryId(base, '');
  const detail = overlay.syntheticView(cache.id, overlay.detailViewId(base.id));
  const browse = detail.children.find(child => child.name === 'KFC browse-packages');
  assert.equal(browse.attributes.link, `EMS_CATEGORY:${category}`);
  assert.equal(adapter.syntheticProductDetail(base.id).titleGroup, base.titleGroup);
  const first = overlay.categoryPage(category, 0, 30);
  const second = overlay.categoryPage(category, 30, 30);
  assert.equal(first.totalNumProducts, 36);
  assert.equal(first.products.length, 30);
  assert.equal(second.products.length, 6);
  assert.deepEqual(Array.from(first.products.slice(0, 2), p => p.packageKind), ['base', 'update']);
  assert.ok([...first.products, ...second.products].every(p => p.titleGroup === base.titleGroup && p.media.images[0].url));
  assert.equal(new Set([...first.products, ...second.products].map(p => p.id)).size, 36);
  assert.equal(JSON.stringify(overlay.categoryPage(category, 0, 30)), JSON.stringify(first));
  const landing = overlay.categoryDefaultView(cache.id, category);
  assert.equal(overlay.syntheticView(cache.id, landing.id).id, landing.id);
  for (const p of [...first.products, ...second.products]) {
    const page = overlay.syntheticView(cache.id, overlay.detailViewId(p.id));
    assert.equal(page.children.find(c => c.name === 'KFC browse-packages').attributes.link, browse.attributes.link);
  }
  const other = products.find(p => p.titleGroup !== base.titleGroup);
  assert.equal(overlay.categoryPage(overlay.packageCategoryId(other, ''), 0, 30).totalNumProducts, 1);
});

test('the C API projection passes the real adapter and local Store layout',
  {skip: !process.env.NATIVE_STORE_PROJECTION}, () => {
    const envelope = JSON.parse(fs.readFileSync(process.env.NATIVE_STORE_PROJECTION, 'utf8'));
    if (process.env.NATIVE_STORE_STAGES) {
      const staged = vm.createContext({});
      vm.runInContext(fs.readFileSync(process.env.NATIVE_STORE_STAGES, 'utf8'), staged);
      assert.deepEqual(JSON.parse(staged.__kfcStoreVisualJsonV1), envelope.storeSafe);
    }
    const {overlay, cache} = activate(envelope.storeSafe);
    const product = envelope.storeSafe.categoryResponse.products[0];
    const all = envelope.storeSafe.categoryPages.flatMap(page => page.products);
    assert.equal(overlay.categoryPage(overlay.packageCategoryId(product, ''), 0, 30).totalNumProducts,
      all.filter(row => row.titleGroup === product.titleGroup).length);
    assert.ok(overlay.syntheticView(cache.id, overlay.detailViewId(product.id)));
    for (const row of all) {
      assert.ok(adapterArt(row));
      assert.ok(overlay.syntheticView(cache.id, overlay.detailViewId(row.id)));
    }
  });

function adapterArt(product) {
  return product.media.images.find(image => image.type === 'MASTER')?.url;
}

test('PKG Manager artwork arms tile recovery and follows recycled product names', () => {
  const origin = 'http://127.0.0.1:8844';
  const packages = Array.from({length: 3}, (_, i) => ({path: `/mnt/usb0/${i}.pkg`,
    title_id: `PPSA0000${i}`, title_name: `Title ${i}`, pkg_type: 'base',
    app_version: '01.000.000', has_icon: i !== 2, can_install: true}));
  const safe = buildStoreSnapshot({version: 1, packages, drives: []}, origin).visual;
  const {context} = activate(safe);
  Object.assign(context, {setTimeout() { return 1; }, clearTimeout() {},
    __kfcStoreBgsAdapterV1: {armVisualOnly() {}}});
  vm.runInContext(fs.readFileSync(path.join(__dirname,
    '../client/apps/store-rnps-js-hook/image-adapter.js'), 'utf8'), context);
  const image = context.__kfcStoreImageAdapterV1;
  assert.equal(image.armVisualOnly({origin, categoryId: safe.categoryResponse.categoryId}), true);
  const exports = {getNetworkImageURL: () => 'delegated', getBoxArtUrl: () => 'delegated'};
  const react = {createElement(type, props) { return {type, props}; }, cloneElement() {}, isValidElement() {}};
  const originalCreate = react.createElement;
  function req() {}
  req.s = 606; req.m = new Array(1774);
  for (const id of [606, 529, 1105, 1107]) req.m[id] = function() {};
  req.c = {606: {i: 606}, 529: {i: 529, exports}, 42: {i: 42, exports: react}};
  assert.equal(image.captureVisualLoader(req), true);
  const type = {type: {render: function m() {}}};
  const products = safe.categoryResponse.products;
  for (const product of [...products, products[0]]) {
    const props = {name: product.id, isLoadingTileData: true, showLoading: true};
    const tile = react.createElement(type, props);
    assert.equal(tile.props.media.uri, adapterArt(product));
    assert.equal(tile.props.isLoadingTileData, false);
    assert.equal(tile.props.showLoading, false);
    assert.equal(props.media, undefined);
    assert.equal(props.isLoadingTileData, true);
    assert.equal(exports.getNetworkImageURL(tile.props.media.uri), tile.props.media.uri);
    tile.props.media.onLoad();
  }
  assert.equal(image.status().recoveredTiles, 4);
  assert.equal(image.status().mediaLoaded, 4);
  for (const url of [origin + '/api/art/pkgmgr-ffffffffffffffffffffffff.png',
    origin + '/api/art/pkgmgr-short.png', adapterArt(products[0]) + '?extra=1',
    adapterArt(products[0]).replace(':8844', ':8845')])
    assert.equal(exports.getNetworkImageURL(url), 'delegated');
  image.uninstall();
  assert.equal(react.createElement, originalCreate);
});

function captureCatalog(context, safe) {
  Object.assign(context, {setTimeout() { return 1; }, clearTimeout() {},
    __kfcStoreBgsAdapterV1: {arm() {}}});
  vm.runInContext(fs.readFileSync(path.join(__dirname,
    '../client/apps/store-rnps-js-hook/catalog-adapter.js'), 'utf8'), context);
  const shim = context.__kfcStoreCatalogAdapterV1;
  assert.equal(shim.armVisualOnly({categoryId: safe.categoryResponse.categoryId}), true);
  const delegated = [];
  class CatalogServerDataSource {
    getCategory(...args) { delegated.push(args); return Promise.resolve('delegated'); }
  }
  function req() {}
  req.s = 606; req.m = new Array(1774);
  req.m[606] = req.m[1107] = function() {};
  req.m[1105] = function(module) { module.exports = {CatalogServerDataSource}; };
  req.c = {606: {i: 606}};
  assert.equal(shim.captureVisualLoader(req), true);
  const module = {exports: {}};
  req.m[1105](module, module.exports, req);
  assert.equal(shim.status().state, 3);
  return {shim, source: new CatalogServerDataSource(), delegated};
}

for (const count of [36, 183, 1000]) test(`local grid receives all ${count} titles before scrolling`, async () => {
  const safe = snapshot();
  const template = safe.categoryPages[0];
  const base = template.products[0];
  const products = Array.from({length: count}, (_, i) => ({...base,
    id: `KF0000-KFCB00000_00-${i.toString(16).toUpperCase().padStart(16, '0')}`,
    name: `Package ${i}`, packageKind: i ? 'dlc' : 'base'}));
  safe.categoryPages = [];
  for (let offset = 0; offset < count; offset += 20)
    safe.categoryPages.push({...template, offset, limit: 20, totalNumProducts: count,
      numProducts: Math.min(20, count - offset), products: products.slice(offset, offset + 20)});
  safe.categoryResponse = safe.categoryPages[0];
  const {overlay, context} = activate(safe);
  const product = safe.categoryResponse.products[0];
  const category = overlay.packageCategoryId(product, '');
  const {shim, source, delegated} = captureCatalog(context, safe);
  const initial = await source.getCategory(category, undefined, 30, 0);
  assert.equal(initial.products.length, count);
  assert.equal(initial.numProducts, count);
  assert.equal(initial.totalNumProducts, count);
  assert.equal(initial.offset, 0);
  assert.equal(initial.limit, 1000);
  assert.equal(new Set(initial.products.map(p => p.id)).size, count);
  // Every item needed by forward/backward scrolling is already present.
  // Re-entering yields identical IDs/order/art, without rotating a window.
  assert.equal(JSON.stringify(await source.getCategory(category, undefined, 30, 0)), JSON.stringify(initial));
  const later = await source.getCategory(category, undefined, 30, 30);
  assert.equal(later.offset, 30);
  assert.equal(later.limit, 30);
  assert.deepEqual(Array.from(later.products, p => p.id), Array.from(initial.products.slice(30, 60), p => p.id));
  assert.equal(shim.status().completeCategoryCalls, 2);
  assert.equal(shim.status().completeCategoryProducts, count);
  await assert.rejects(source.getCategory(category, undefined, 0, 0), /Invalid/);
  assert.equal(await source.getCategory('ordinary-category', undefined, 30, 0), 'delegated');
  assert.equal(delegated.length, 1);
  // Standard layouts retain their requested pagination contract.
  const status = overlay.status;
  overlay.status = () => ({...status(), localFallback: false});
  assert.equal((await source.getCategory(category, undefined, 30, 0)).products.length, 30);
  overlay.status = status;
  const page = overlay.categoryPage;
  overlay.categoryPage = (...args) => ({...page(...args), totalNumProducts: count + 1});
  await assert.rejects(source.getCategory(category, undefined, 30, 0), /unavailable/);
  overlay.categoryPage = page;
  shim.uninstall();
  assert.equal(await source.getCategory(category, undefined, 30, 0), 'delegated');
});


test('native V2 publication renders custom tabs from a missing layout cache', {skip: !process.env.STORE_V2_PROJECTION}, () => {
  const file = process.env.STORE_V2_PROJECTION;
  assert.ok(file, 'Run the native API regression first and supply STORE_V2_PROJECTION');
  const safe = JSON.parse(fs.readFileSync(file, 'utf8')).storeSafe;
  const {overlay, cache, adapter} = activate(safe);
  assert.equal(overlay.status().mode, 'draft_v2');
  assert.equal(cache.navTree.items.length, 7);
  assert.ok(cache.navTree.items.some(tab => tab.slug === 'KFCV2_MY_GAMES'));
  const rendered = JSON.stringify(cache);
  assert.ok(rendered.includes('127.0.0.1:8844/api/art/'));
  assert.ok(!rendered.includes('smb://'));
  const products = safe.categoryPages.flatMap(page => page.products);
  const card = overlay.syntheticView(cache.id, overlay.detailViewId(products[0].id));
  assert.ok(card);
  assert.ok(adapter.nativeStoreLayoutV2());
});


test('seeded flexible shelves and banners render without a native layout cache', () => {
  const {defaultLayout} = require('../backend/src/native-store-layout');
  const {seedDraft, reconcileLayoutToCatalog} = require('../backend/src/native-store-layout-v2');
  const safe = snapshot();
  const ids = new Set(safe.categoryPages.flatMap(page => page.products.map(product => product.id)));
  safe.nativeStoreLayoutV2 = reconcileLayoutToCatalog(seedDraft(defaultLayout()), ids).layout;
  delete safe.nativeStoreLayout;
  const {overlay, cache} = activate(safe);
  assert.equal(overlay.status().mode, 'draft_v2');
  assert.ok(cache.navTree.items.length > 1);
  assert.ok(JSON.stringify(cache).includes('127.0.0.1:8844/api/art/'));
  assert.ok(overlay.syntheticView(cache.id, overlay.detailViewId(safe.categoryResponse.products[0].id)));
});

test('native Original preset uses flexible sections without a cached scene', {skip: !process.env.STORE_ORIGINAL_PROJECTION}, () => {
  const safe = JSON.parse(fs.readFileSync(process.env.STORE_ORIGINAL_PROJECTION, 'utf8')).storeSafe;
  const {overlay, cache} = activate(safe);
  assert.equal(overlay.status().mode, 'draft_v2');
  assert.equal(cache.navTree.items.length, 5);
  assert.ok(cache.views.some(view => view.type === 'STORE_STANDARD_VIEW' &&
    view.children?.some(child => child.attributes?.text === 'KFC highlights')));
  for (const tab of cache.navTree.items) for (const item of tab.items) {
    const row = cache.views.find(view=>view.id===item.links[0].link.slice(9));
    assert.equal(new Set(row.children.map(c=>c.zoneId)).size,row.children.length, row.attributes.reportingName);
    assert.equal(new Set(row.children.map(c=>c.id)).size,row.children.length);
  }
  const carousel = cache.views.find(view => view.children?.some(c => c.attributes?.imageUrl?.endsWith('&original=stage')));
  assert.ok(carousel);
  const slides = overlay.originalHighlights();
  assert.equal(slides.length,6);
  assert.equal(carousel.children.filter(c=>c.attributes?.imageUrl?.endsWith('&original=stage')).length,1);
  const thumbs = carousel.children.filter(c => c.attributes?.imageUrl?.includes('&slide='));
  assert.equal(thumbs.length,6);
  const captions = carousel.children.filter(c=>c.name.startsWith('KFC caption-'));
  assert.equal(captions.length,6);
  assert.equal(carousel.children.filter(c=>c.componentType==='SIMPLE-TEXT').length,7);
  const paired = cache.views.find(v=>v.children?.some(c=>c.attributes?.imageUrl?.endsWith('&original=pair')));
  assert.ok(paired);
  const cards = paired.children.filter(c=>c.componentType==='IMAGE' && c.attributes.isFocusable);
  const actions = paired.children.filter(c=>c.attributes.text?.startsWith('View package'));
  assert.equal(cards.length,2);
  assert.equal(actions.length,2);
  assert.notEqual(actions[0].attributes.link,actions[1].attributes.link);
  cards.forEach((c,i)=>{
    assert.equal(actions[i].attributes.isButton,false);
    assert.equal(actions[i].attributes.isFocusable,true);
    assert.equal(actions[i].height,48);
    assert.equal(c.attributes.link,actions[i].attributes.link);
    assert.equal(c.attributes.altText,paired.children.find(t=>t.name==='KFC name-'+i).attributes.text);
  });
  for (const [index, thumb] of thumbs.entries()) {
    assert.equal(thumb.attributes.previewLink,undefined);
    assert.equal(carousel.extendedAttributes.groups,undefined);
    assert.equal(thumb.attributes.imageUrl,slides[index].thumb);
    assert.equal(thumb.zoneId,slides[index].zone);
    assert.equal(thumb.id,slides[index].component);
    assert.equal(thumb.attributes.link,slides[index].link);
    assert.equal(thumb.offsetX,172 + index*268);
    assert.equal(thumb.offsetY,515);
    assert.equal(captions[index].offsetX,thumb.offsetX);
    assert.ok(captions[index].offsetY >= thumb.offsetY + thumb.height);
    const title = captions[index].attributes.text;
    assert.ok(title && thumb.attributes.altText.startsWith(title.replace(/\.\.\.$/,'')));
    assert.equal(slides[index].stage,thumb.attributes.imageUrl.split('&slide=')[0].replace('=tile','=stage'));
  }
  assert.ok(cache.views.some(v => v.attributes.height === 418 &&
    v.children.some(c => c.attributes?.imageUrl?.endsWith('?v=21&original=billboard'))));
  assert.ok(JSON.stringify(cache).includes('Browse all'));
  assert.ok(JSON.stringify(cache).includes('127.0.0.1:8844/api/art/'));
});

test('Original groups landing cards and routes the two edition badges to distinct details', async () => {
  const safe = snapshot();
  const items = safe.categoryPages.flatMap(p => p.products);
  const bases = items.filter(p=>p.packageKind==='base');
  assert.equal(bases.length,2);
  bases[0].targetPlatforms=['PS4'];
  bases[1].targetPlatforms=['PS5'];
  for (const item of items) item.titleName='Two editions';
  safe.categoryResponse=safe.categoryPages[0];
  safe.nativeStoreLayoutV2 = require('../backend/src/native-store-original').originalPreset().layout;
  delete safe.nativeStoreLayout;
  const {overlay,cache,context}=activate(safe);
  const dual = cache.views.find(v=>v.children?.some(c=>c.attributes?.imageUrl?.endsWith('/platform/both.png')));
  assert.ok(dual);
  const images=dual.children.filter(c=>c.componentType==='IMAGE' && c.attributes?.isFocusable);
  assert.equal(images.length,1);
  const target=images[0].attributes.link.slice(9);
  const picker=overlay.syntheticView(cache.id,target);
  assert.ok(picker);
  const choices=picker.children.filter(c=>c.attributes?.isFocusable);
  assert.equal(choices.length,2);
  assert.equal(choices[0].attributes.link,'EMS_VIEW:'+overlay.detailViewId(bases[1].id));
  assert.equal(choices[1].attributes.link,'EMS_VIEW:'+overlay.detailViewId(bases[0].id));
  const library=cache.views.find(v=>v.children?.some(c=>c.name==='KFC all-heading'));
  const {source,shim}=captureCatalog(context,safe);
  const games=await source.getCategory(library.children[0].attributes.categoryId,undefined,30,0);
  assert.equal(games.products.length,1);
  assert.equal(shim.editionPicker(games.products[0].id),target);
  const all=overlay.syntheticView(cache.id,library.children.find(c=>c.name==='KFC mode').attributes.link.slice(9));
  await source.getCategory(all.children[0].attributes.categoryId,undefined,30,0);
  assert.equal(shim.editionPicker(games.products[0].id),null);
  const sizes=bases.map(base=>{
    const group=overlay.categoryPage(overlay.packageCategoryId(base,''),0,50);
    assert.ok(group.products.every(row=>row.titleGroup===base.titleGroup));
    return group.totalNumProducts;
  });
  assert.deepEqual(sizes.sort((a,b)=>a-b),[1,36]);
});
test('All library scrolls through one ordered category and sorts on the mounted view', {skip: !process.env.STORE_ORIGINAL_PROJECTION}, async () => {
  const safe = JSON.parse(fs.readFileSync(process.env.STORE_ORIGINAL_PROJECTION,'utf8')).storeSafe;
  const {overlay,cache,context,adapter}=activate(safe);
  const source=safe.categoryPages.flatMap(p=>p.products);
  const entry=cache.views.flatMap(v=>Array.from(v.children))
    .find(c=>c.name.startsWith('KFC browse-') && c.attributes.link?.startsWith('EMS_VIEW:'));
  assert.ok(entry);
  const load=node=>overlay.syntheticView(cache.id,node.attributes.link.slice(9));
  const role=(view,r)=>view.children.find(c=>c.name==='KFC '+r);
  const category=view=>view.children[0].attributes.categoryId;
  const rows=view=>Array.from(overlay.categoryPage(category(view),0,1000).products);
  const first=load(entry);
  assert.equal(first.type,'STORE_REGULAR_GRID_VIEW');
  assert.equal(first.children.filter(c=>c.componentType==='GRID').length,1);
  assert.equal(first.children[0].attributes.isExpandable,true);
  assert.ok(!role(first,'previous') && !role(first,'next'));
  assert.ok(role(first,'all-heading').attributes.text.includes('games'));
  const grouped=rows(first).map(p=>p.titleName || p.titleGroup || p.id);
  assert.equal(grouped.length,new Set(grouped).size);
  const packages=load(role(first,'mode'));
  assert.equal(rows(packages).length,source.length);
  const sizes=load(role(packages,'sort-Size'));
  const bySize=p=>p.sizeBytes||0;
  const allSizes=source.map(bySize).sort((a,b)=>b-a);
  assert.deepEqual(rows(sizes).map(bySize),allSizes);
  assert.deepEqual(rows(load(role(sizes,'sort-Size'))).map(bySize),allSizes.reverse());
  for(const [sort,fn] of [['Title',p=>p.name.toLowerCase()],['Platform',p=>(p.targetPlatforms[0]||'').toLowerCase()],['Type',p=>p.packageKind]]) {
    const view=sort==='Title'?packages:load(role(packages,'sort-'+sort));
    assert.deepEqual(rows(view).map(fn),source.map(fn).sort());
  }
  assert.equal(overlay.syntheticView('wrong',packages.id),null);
  assert.equal(overlay.categoryDefaultView(cache.id,category(packages)).id,packages.id);
  const response=await context.fetch('https://test.playstation.net/api/ems/v2/experiences/'+cache.id+'/views/'+packages.id);
  assert.equal((await response.json()).id,packages.id);
  const {source:catalog}=captureCatalog(context,safe);
  const full=await catalog.getCategory(category(packages),undefined,30,0);
  assert.equal(full.numProducts,source.length);
  assert.equal(new Set(full.products.map(p=>p.id)).size,source.length);
  for(let start=30;start<source.length;start+=30){
    const part=await catalog.getCategory(category(packages),undefined,30,start);
    assert.deepEqual(part.products,full.products.slice(start,start+30));
  }
  // Simulate the React component boundary and the same action dispatcher
  // used by native controls. Unmounted and unrelated targets must pass through.
  assert.ok(adapter.confirmDetailViewsInExperience(cache));
  assert.ok(adapter.status().detailViewsEnabled);
  Object.assign(context,{__kfcStoreBgsAdapterV1:{armVisualOnly(){}}});
  for(const name of ['image-adapter','navigation-adapter'])
    vm.runInContext(fs.readFileSync(path.join(__dirname,'../client/apps/store-rnps-js-hook',name+'.js'),'utf8'),context);
  const image=context.__kfcStoreImageAdapterV1, nav=context.__kfcStoreNavigationAdapterV1;
  assert.ok(image.armVisualOnly({origin:'http://127.0.0.1:8844',categoryId:safe.categoryResponse.categoryId}));
  assert.ok(nav.armVisualOnly());
  let current=null,cleanup;
  const react={createElement(type,props){return {type,props};},cloneElement(){},isValidElement(){},
    useState(){return [current,v=>{current=v;}];},useEffect(fn){if (!cleanup)cleanup=fn();}};
  const dispatcher={executeActions(){return 'native';}};
  function req(){}
  req.s=606;req.m=new Array(1774);
  for(const id of [606,529,1105,1107])req.m[id]=function(){};
  req.m[524]=m=>{m.exports=dispatcher;};
  // All on 13.60 captures React, but may never import the optional image module.
  react.Fragment=Symbol('Fragment');
  const runtime={Fragment:react.Fragment,jsx(type,props,key){return {type,props,key};},jsxs(type,props,key){return {type,props,key};}};
  req.c={96:{i:96,exports:runtime},606:{i:606},42:{i:42,exports:react}};
  assert.ok(image.captureVisualLoader(req));
  assert.equal(image.status().state,2);
  assert.equal(image.status().renderReady,true);
  assert.ok(nav.captureVisualLoader(req));
  req.m[524]({}, {}, req);
  const press=id=>dispatcher.executeActions([{type:'NAVIGATE',targetType:'EMS_VIEW',target:id}]);
  assert.equal(press(packages.id),'native');
  const el=react.createElement(function NativeScreen(){},{view:first});
  const render=()=>el.type(el.props).props.view;
  assert.equal(render(),first);
  assert.equal(press(packages.id),undefined);
  assert.equal(category(render()),category(packages));
  assert.equal(press(sizes.id),undefined);
  assert.equal(render().id,first.id);
  assert.equal(category(render()),category(sizes));
  assert.equal(press(first.id),'native');
  assert.equal(press(overlay.detailViewId(source[0].id)),'native');
  assert.equal(image.status().liveSorts,2);
  cleanup();
  assert.equal(press(packages.id),'native');
  // Standalone All may only supply individual EMS records, in any order.
  const list=Array.from(first.children).map(node=>{
    const part=runtime.jsx(function NativeChild(){},{componentData:node},node.zoneId);
    const cell={value:null};
    cell.render=()=>{
      react.useState=()=>[cell.value,v=>{cell.value=v;}];
      react.useEffect=fn=>{if (!cell.unmount) cell.unmount=fn();};
      return part.type(part.props);
    };
    return cell;
  });
  for(const cell of list.slice(1)) cell.render();
  assert.equal(press(packages.id),'native');
  assert.ok(list.every(cell=>cell.value===null));
  list[0].render();
  assert.equal(image.status().pieces,list.length);
  assert.equal(press(packages.id),undefined);
  assert.equal(list[0].render().props.componentData.attributes.categoryId,category(packages));
  assert.equal(list[0].render().key,packages.children[0].zoneId);
  assert.equal(list[1].render().props.componentData.attributes.text,role(packages,'all-heading').attributes.text);
  assert.equal(list[2].render().key,first.children[2].zoneId);
  const trigger=runtime.jsx('Button',{link:'EMS_VIEW:'+sizes.id,onPress(){return 'native';}});
  assert.equal(trigger.props.onPress(),undefined);
  assert.equal(image.status().localPress,1);
  assert.equal(image.status().splitSorts,2);
  assert.equal(list[0].render().props.componentData.attributes.categoryId,category(sizes));
  assert.equal(list[3].render().props.componentData.attributes.text,role(sizes,'sort-Size').attributes.text);
  assert.equal(press(first.id),'native');
  assert.equal(press(overlay.detailViewId(source[0].id)),'native');
  for(const cell of list) cell.unmount();
  assert.equal(image.status().pieces,0);
  assert.equal(trigger.props.onPress(),'native');
  nav.uninstall(); image.uninstall();
});

function freshLibrary() {
  const safe=snapshot();
  safe.nativeStoreLayoutV2 = require('../backend/src/native-store-original').originalPreset().layout;
  delete safe.nativeStoreLayout;
  const app=activate(safe);
  const entry=app.cache.views.find(v=>v.children?.some(c=>c.name==='KFC all-heading'));
  assert.ok(entry);
  return {...app,entry,safe};
}

test('each All sort and category is available on first lookup in a new JS instance',()=>{
  const {overlay,entry}=freshLibrary();
  const ids=new Set([entry.id]);
  for (const id of ids) {
    const view=overlay.libraryView(id);
    for (const control of view.children.slice(2)) {
      const next=control.attributes.link.slice(9);
      assert.ok(overlay.librarySort(id,next));
      ids.add(next);
    }
    const fresh=freshLibrary();
    assert.ok(fresh.overlay.isLibraryRoute(id));
    const category=view.children[0].attributes.categoryId;
    assert.ok(fresh.overlay.categoryPage(category,0,30).products.length);
    const resolved=fresh.overlay.syntheticView(fresh.cache.id,id);
    assert.equal(resolved.children[0].attributes.categoryId,category);
  }
  assert.equal(ids.size,15); // entry + 3 game and 4 package keys, both directions
  assert.ok(!overlay.isLibrarySort(entry.id));
  assert.ok(!overlay.isLibraryRoute('toString'));
});

test('flattened All controls sort in one route, with stack replacement and one Back for old entries',()=>{
  const {context,overlay,adapter,cache,safe,entry}=freshLibrary();
  context.__kfcStoreBgsAdapterV1={armVisualOnly(){}};
  assert.ok(adapter.confirmDetailViewsInExperience(cache));
  const trace=[];
  Object.assign(context,{setTimeout(){return 1;},clearTimeout(){}});
  context.__kfcStoreDiagnosticsV1={sort:stage=>trace.push(stage)};
  for (const name of ['search-back-adapter','navigation-adapter','image-adapter'])
    vm.runInContext(fs.readFileSync(path.join(__dirname,'../client/apps/store-rnps-js-hook',name+'.js'),'utf8'),context);
  const image=context.__kfcStoreImageAdapterV1, nav=context.__kfcStoreNavigationAdapterV1;
  const screen=context.__kfcStoreSearchBackAdapterV1;
  assert.ok(screen.armVisualOnly());
  assert.ok(nav.armVisualOnly());
  assert.ok(image.armVisualOnly({origin:'http://127.0.0.1:8844',categoryId:safe.categoryResponse.categoryId}));
  const detail={routeName:'StandaloneView',key:'detail',params:{link:'EMS_VIEW:other'}};
  const top={routeName:'StandaloneView',key:'all',params:{link:'EMS_VIEW:'+entry.id}};
  let stack={index:1,routes:[{routeName:'Main'},top]}, back=0, delegated=0, current, cleanup;
  const actions=[];
  const ref={state:{nav:stack},dispatch(action){actions.push(action); return true;}};
  const react={createElement(type,props,children){return {type,props,children};},
    cloneElement(el,props){return {...el,props:{...el.props,...props}};},isValidElement(){return true;},
    useState(id){return [current||id,next=>{current=next;}];},
    useEffect(fn){if(!cleanup)cleanup=fn();},Fragment:Symbol('fragment')};
  const standalone={default({navigation}){
    assert.equal(navigation.getParam('link'),navigation.state.params.link);
    return {props:{link:navigation.getParam('link'),onBackKeyDown:()=>++delegated}};
  }};
  const dispatcher={executeActions(){return 'native';}};
  function req(i){
    if(i===86) return {NavigationService:{navigatorRef:{current:ref}}};
    if(i===486) return {NavigationActions:{pop:opts=>({type:'POP',...opts})}};
    if(i===2) return react;
  }
  req.s=606;req.m=new Array(1774);
  for (const id of [606,529,1105,1107,524,1533])req.m[id]=function(){};
  req.c={606:{i:606},2:{i:2,exports:react},1533:{i:1533,exports:standalone},524:{i:524,exports:dispatcher}};
  assert.ok(screen.captureVisualLoader(req));
  assert.ok(nav.captureVisualLoader(req));
  assert.ok(image.captureVisualLoader(req));
  const props=route=>({navigation:{state:route,getParam:name=>route.params[name],goBack(){++back;}}});
  const host=standalone.default(props(top));
  function render(){
    const inner=host.type(host.props);
    return inner.type(inner.props).props;
  }
  const native=()=> 'native';
  let view=entry;
  assert.equal(render().link,top.params.link);
  for (const [index,path] of [[3,'text'],[3,'zone'],[4,'action'],[5,'link'],[2,'dispatcher'],[6,'name']]) {
    const control=view.children[index], link=control.attributes.link;
    const action={type:'NAVIGATE',targetType:'EMS_VIEW',target:link.slice(9)};
    if(path==='dispatcher') assert.equal(dispatcher.executeActions([action]),undefined);
    else {
      const config={
        text:{onPress:native},zone:{onSelect:native,model:{zoneId:control.zoneId}},
        action:{onPress:native,node:{actions:[action]}},link:{onPress:native,model:{telemetryData:{interactLink:link}}},
        name:{onPress:native,name:control.name}
      }[path];
      const button=react.createElement('Pressable',config,path==='text'?{props:{children:control.attributes.text}}:null);
      assert.equal((button.props.onPress||button.props.onSelect)(),undefined);
    }
    assert.equal(render().link,link);
    view=overlay.libraryView(action.target);
    assert.equal(top.params.link,'EMS_VIEW:'+entry.id);
  }
  assert.equal(screen.status().localSorts,6);
  assert.equal(actions.length,0);
  assert.equal(stack.routes.length,2);
  assert.ok(trace.includes('bind-text') && trace.includes('navigate'));
  assert.equal(react.createElement('Button',{onPress:native,children:['Size','Type']}).props.onPress,native);
  assert.equal(react.createElement('Button',{onPress:native,productId:'x',children:'Size'}).props.onPress,native);
  const backHandler=render().onBackKeyDown;
  assert.equal(backHandler(),true);
  assert.equal(backHandler(),true);
  assert.equal(back,1);
  stack.routes=[{routeName:'Main'},detail,{...top,key:'older'},top]; stack.index=3;
  assert.equal(render().onBackKeyDown(),true);
  assert.equal(actions[0].type,'POP');
  assert.equal(actions[0].n,2);
  cleanup();
  const target=entry.children[3].attributes.link.slice(9);
  assert.equal(screen.sortLibrary(target),true);
  assert.equal(actions[1].type,'Navigation/REPLACE');
  assert.equal(actions[1].params.link,'EMS_VIEW:'+target);
  stack.routes.push(detail); stack.index++;
  assert.equal(screen.sortLibrary(target),false);
  standalone.default(props(detail)).props.onBackKeyDown();
  assert.equal(delegated,1);
  assert.equal(actions.length,2);
  assert.equal(screen.status().errors,0);
  image.uninstall(); nav.uninstall(); screen.uninstall();
});

function pickerHarness(safe) {
  if (!safe) {
    safe=snapshot();
    safe.nativeStoreLayoutV2=require('../backend/src/native-store-original').originalPreset().layout;
    delete safe.nativeStoreLayout;
    const rows=safe.categoryPages.flatMap(c=>c.products);
    const group=rows.find(p=>p.packageKind==='update').titleGroup;
    for (const p of rows) p.targetPlatforms=[p.titleGroup===group?'PS5':'PS4'];
    safe.categoryResponse=safe.categoryPages[0];
  }
  const products=safe.categoryPages.flatMap(c=>c.products);
  if (products.length===37) products.sort((a,b)=>{
    const rank=p=>p.targetPlatforms[0]==='PS4'?3:['base','update','dlc'].indexOf(p.packageKind);
    return rank(a)-rank(b);
  });
  const server={calls:[],states:{},reject:false};
  async function fetch(url,opts) {
    assert.equal(url,'http://127.0.0.1:8844/api/store/selection');
    assert.equal(opts.headers.Authorization,'Bearer '+'f'.repeat(64));
    assert.equal(opts.method,'POST');
    const request=JSON.parse(opts.body);
    server.calls.push(request);
    const rows=products.filter(p=>p.titleGroup===request.group);
    const items=Object.fromEntries(rows.map(p=>[p.id,server.states[p.id]||'available']));
    const baseReady=rows.some(p=>p.packageKind==='base' && ['queued','installed'].includes(items[p.id]));
    if(request.progress) {
      if (server.poll) return server.poll();
      return {status:200,json:async()=>({progress:server.progress||{}})};
    }
    if(!request.selected) return {status:200,json:async()=>({items,baseReady})};
    assert.ok(request.selected.every(id=>items[id]==='available'));
    if(server.reject)return {status:409,json:async()=>({error:'Storage unavailable'})};
    return {status:202,json:async()=>({queued:request.selected.length})};
  }
  const app=activate(safe,{state:'signed_in'},fetch);
  return {...app,safe,server,products};
}

test('installer picker maintains selection across eight-row windows and retries a rejected batch',async()=>{
  const {overlay,cache,server,products}=pickerHarness();
  const id=overlay.detailViewId(products[0].id);
  const detail=overlay.syntheticView(cache.id,id);
  assert.equal(detail.children[0].componentType,'IMAGE');
  assert.ok(detail.children[0].offsetX<detail.children.find(c=>c.name==='KFC pick-row0').offsetX);
  assert.ok(!JSON.stringify(cache).includes('f'.repeat(64)));
  const m=overlay.openPicker(id);
  await m.start();
  assert.match(m.state('total').text,/1 of 36/);
  m.press('row1');m.press('row2');m.focus('cursor8');m.focus('install');m.press('row7');
  assert.match(m.state('range').text,/^2.*9 of 36/);
  assert.match(m.state('total').text,/4 of 36/);
  m.focus('cursor0');m.focus('install');assert.match(m.state('row2').text,/^\u2611/);
  m.press('all');assert.match(m.state('total').text,/36 of 36/);
  m.press('all');assert.ok(m.state('install').disabled);
  m.press('row2');assert.ok(m.state('install').disabled);
  m.press('base');m.press('row1');m.press('row2');
  server.reject=true;
  await m.press('install');
  assert.match(m.state('status').text,/Storage unavailable/);
  assert.equal(m.state('install').disabled,false);
  server.reject=false;
  const submit=m.press('install');m.press('install');await submit;
  assert.equal(server.calls.filter(c=>c.selected).length,2);
  assert.equal(server.calls.at(-1).selected.length,3);
  assert.equal(m.state('row0').disabled,true);
  assert.match(m.state('status').text,/3 packages queued/);
  server.states[products[0].id]='installed';
  await m.press('refresh');
  assert.match(m.state('row0').text,/Installed/);
  assert.ok(!m.state('row1').disabled);
  m.close();assert.equal(overlay.livePicker(),null);
});

test('installer picker blocks installed packages and isolates platform choices',async()=>{
  const {overlay,cache,server,products}=pickerHarness();
  const first=products[0],other=products.at(-1);
  const id=overlay.detailViewId(first.id), view=overlay.syntheticView(cache.id,id);
  const edition=view.children.find(c=>c.name==='KFC pick-edition');
  assert.equal(edition.attributes.text,'Switch to PS4');
  assert.equal(edition.attributes.link,'EMS_VIEW:'+id);
  assert.ok(!cache.views.some(v=>v.children.some(c=>c.name==='KFC edition-0')));
  const rows=overlay.pickerRoute(id).group.rows;
  for(const p of rows.slice(0,3))server.states[p.id]='installed';
  server.states[rows[3].id]='queued';
  const picker=overlay.openPicker(id);
  await picker.start();
  for (const role of ['base','row0','row1','row2','row3']) {
    assert.ok(picker.state(role).disabled);
    picker.press(role);
  }
  assert.match(picker.state('total').text,/^0 of/);
  picker.press('all');
  assert.match(picker.state('total').text,/32 of 36/);
  await picker.press('install');
  assert.equal(server.calls.at(-1).selected.length,32);
  await picker.press('edition');
  assert.equal(overlay.livePicker(),picker);
  assert.equal(picker.state('platform').text,'PS4');
  assert.equal(picker.state('edition').text,'Switch to PS5');
  assert.match(picker.state('total').text,/1 of 1/);
  assert.equal(picker.state('row1').hidden,true);
  assert.equal(server.calls.at(-1).group,other.titleGroup);
  await picker.press('install');
  assert.deepEqual(server.calls.at(-1).selected,[other.id]);
  picker.close();
});

test('installer picker renders native labels and changes checkbox state on a press',async()=>{
  const {context,overlay,safe,server,products}=pickerHarness();
  const id=overlay.detailViewId(products[0].id);
  context.__kfcStoreBgsAdapterV1={armVisualOnly(){}};
  const callbacks=[];
  const react={createElement(type,props,child){return {type,props,child};},cloneElement(){},isValidElement(){},
    useState(v){return [typeof v==='function'?v():v,()=>{}];},useEffect(fn){callbacks.push(fn());}};
  const standalone={default(){return {props:{onBackKeyDown(){}}};}};
  function req(i){if(i===2)return react;}
  req.s=606;req.m=new Array(1774);
  for (const n of [606,529,1105,1107,524,1533])req.m[n]=function(){};
  req.c={606:{i:606},2:{i:2,exports:react},1533:{i:1533,exports:standalone}};
  for(const name of ['search-back-adapter','image-adapter'])
    vm.runInContext(fs.readFileSync(path.join(__dirname,'../client/apps/store-rnps-js-hook',name+'.js'),'utf8'),context);
  const screen=context.__kfcStoreSearchBackAdapterV1,image=context.__kfcStoreImageAdapterV1;
  assert.ok(screen.armVisualOnly() && screen.captureVisualLoader(req));
  assert.ok(image.armVisualOnly({origin:'http://127.0.0.1:8844',categoryId:safe.categoryResponse.categoryId}));
  assert.ok(image.captureVisualLoader(req));
  server.states[products[0].id]='installed';
  const host=standalone.default({navigation:{state:{key:'details'},getParam:()=> 'EMS_VIEW:'+id}});
  host.type(host.props);
  await new Promise(resolve=>setImmediate(resolve));
  const rows=overlay.pickerRoute(id).view.children.filter(c=>c.name.startsWith('KFC pick-row'));
  const label=row=>react.createElement('Text',{style:{}},row.attributes.text);
  const base=label(rows[0]),update=label(rows[1]);
  const panelNode=overlay.pickerRoute(id).view.children.find(c=>c.name==='KFC surface-panel0');
  assert.equal(rows[0].offsetY-panelNode.offsetY,20);
  assert.match(update.type(update.props).child,/^\[  \]/);
  const muted=base.type(base.props);
  assert.ok(muted.props.style.opacity<1);
  assert.match(muted.child,/Installed/);
  const model=overlay.livePicker();
  const nodes=overlay.pickerRoute(id).view.children;
  const cursor=i=>nodes.find(c=>c.name==='KFC pick-cursor'+i);
  const pressable=i=>react.createElement('Pressable',{name:cursor(i).zoneId,onFocus(){return 34;},onPress(){throw Error('unexpected navigation');}});
  const button=pressable(1);
  const control=button.type(button.props).props;
  assert.equal(control.onFocus(),34);
  control.onPress();
  assert.match(update.type(update.props).child,/\u2611/);
  const graphic=role=>react.createElement('Image',{source:{uri:nodes.find(c=>c.name==='KFC surface-'+role).attributes.imageUrl}});
  const panel=graphic('panel1'),meter=graphic('meter'),back=graphic('meterBack');
  const graphics=nodes.filter(n=>/^KFC surface-meter/.test(n.name));
  assert.equal(graphics.length,2);
  assert.ok(graphics[0].offsetZ<graphics[1].offsetZ);
  assert.deepEqual(graphics.map(n=>[n.offsetX,n.offsetY,n.width,n.height])[0],
    graphics.map(n=>[n.offsetX,n.offsetY,n.width,n.height])[1]);
  let loads=0;
  meter.props.args[1].key='fixed-bar';
  meter.props.args[1].onLoad=()=>{loads++;};
  const source=el=>el.type(el.props).props.source.uri;
  assert.match(source(panel),/row-1-focus\.png$/);
  const ninth=pressable(8);
  ninth.type(ninth.props).props.onFocus({nativeEvent:{focused:true}});
  assert.equal(model.state('range').text,'Package 9 of 36');
  assert.match(source(panel),/row-1-normal\.png$/);
  model.focus('cursor0');model.focus('install');
  assert.match(source(panel),/row-1-selected\.png$/);
  assert.match(source(back),/meter-hold\.png$/);
  const before=meter.type(meter.props).props;
  assert.equal(before.key,'fixed-bar');
  assert.match(source(meter),/meter-off\.png$/);
  const timers=new Map();
  context.setTimeout=(fn,ms)=>{timers.set(fn,ms);return fn;};
  context.clearTimeout=fn=>timers.delete(fn);
  server.states[products[1].id]='queued';
  server.progress={[products[1].id]:{phase:'installing',bytes:5,total:20}};
  await model.press('refresh');
  const run=Array.from(timers.keys())[0];timers.delete(run);run();
  await new Promise(resolve=>setImmediate(resolve));
  assert.match(source(meter),/meter-25\.png$/);
  const front=meter.type(meter.props).props;
  assert.equal(front.key,before.key);
  assert.equal(front.fadeDuration,0);
  assert.equal(timers.size,2);
  front.onLoad();
  assert.equal(loads,1);assert.equal(timers.size,1);
  assert.match(source(back),/meter-25\.png$/);
  server.progress[products[1].id].bytes=10;
  const next=Array.from(timers.keys())[0];timers.delete(next);next();
  await new Promise(resolve=>setImmediate(resolve));
  assert.match(source(meter),/meter-50\.png$/);
  front.onLoad();
  assert.match(source(back),/meter-25\.png$/);
  const delayed=Array.from(timers.keys()).find(fn=>timers.get(fn)===450);
  timers.delete(delayed);delayed();
  assert.match(source(back),/meter-50\.png$/);
  assert.equal(model.state('install').text,'Installing');
  const art=react.createElement('Image',{source:{uri:model.originalCover}});
  assert.equal(art.type(art.props).props.source.uri,model.cover());
  const edition=react.createElement('Pressable',{name:'KFC pick-edition',onPress(){throw Error('pushed edition');}});
  edition.type(edition.props).props.onPress();
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(model.state('platform').text,'PS4');
  assert.equal(art.type(art.props).props.source.uri,model.cover());
  assert.equal(button.type(button.props),null);
  front.onLoad();
  assert.match(source(back),/meter-hold\.png$/);
  assert.match(source(meter),/meter-off\.png$/);
  callbacks.reverse().forEach(f=>f && f());
  screen.uninstall();image.uninstall();
});

test('installer picker on a full catalog', {skip:!process.env.STORE_ORIGINAL_PROJECTION},async()=>{
  const safe=JSON.parse(fs.readFileSync(process.env.STORE_ORIGINAL_PROJECTION,'utf8')).storeSafe;
  const {overlay,cache,products}=pickerHarness(safe);
  const versions=products.filter(p=>p.titleName==='Grand Theft Auto V' && p.packageKind==='base');
  if(versions.length===2) {
    for (const p of versions) {
      const view=overlay.syntheticView(cache.id,overlay.detailViewId(p.id));
      const link=view.children.find(c=>c.name==='KFC pick-edition').attributes.link;
      assert.equal(link,'EMS_VIEW:'+view.id);
      const m=overlay.openPicker(view.id);await m.start();
      assert.match(m.state('total').text,/^1 of/);
      const other=versions.find(q=>q!==p);
      await m.press('edition');
      assert.equal(m.state('platform').text,other.targetPlatforms[0]);
      assert.equal(m.cover(),other.media.images[0].url);
      assert.equal(m.id,view.id);
      await m.press('edition');
      assert.equal(m.state('platform').text,p.targetPlatforms[0]);
      m.close();
    }
  }
  assert.ok(products.every(p=>overlay.pickerRoute(overlay.detailViewId(p.id))));
});

test('Circle on standalone installers preserves the native handler without replacing or popping routes',()=>{
  const {overlay,cache,context,products}=pickerHarness();
  assert.ok(!cache.views.some(v=>v.children.some(c=>c.name==='KFC edition-0')));
  const ps5=overlay.detailViewId(products[0].id),ps4=overlay.detailViewId(products.at(-1).id);
  let calls=0,changes=0;
  const stock=()=>{calls++;return 'native';};
  const nativeScreen=()=>({props:{onBackKeyDown:stock}});
  const standalone={default:nativeScreen};
  const mutate=()=>{changes++;return true;};
  const nav={routes:[],index:0};
  const ref={state:{nav},dispatch:mutate};
  const react={createElement(type,props){return {type,props};},cloneElement:mutate,
    useState(fn){return [fn(),()=>{}];},useEffect(){}};
  function req(id){
    if(id===2)return react;
    if(id===86)return {NavigationService:{navigatorRef:{current:ref},navigate:mutate}};
    if(id===486)return {NavigationActions:{pop:mutate}};
  }
  req.s=606;req.m=new Array(1774);req.m[1533]=()=>{};
  req.c={606:{i:606},1533:{i:1533,exports:standalone}};
  context.__kfcStoreBgsAdapterV1={};
  vm.runInContext(fs.readFileSync(path.join(__dirname,'../client/apps/store-rnps-js-hook/search-back-adapter.js'),'utf8'),context);
  const screen=context.__kfcStoreSearchBackAdapterV1;
  assert.ok(screen.armVisualOnly() && screen.captureVisualLoader(req));
  for (const link of ['EMS_VIEW:'+ps5,{type:'EMS_VIEW',id:ps4}]) {
    const route={key:'game',routeName:'StandaloneView',params:{link}};
    nav.routes=typeof link==='string'?[route]:[{routeName:'Main',key:'root'},route];
    nav.index=nav.routes.length-1;
    const navigation={state:route,getParam:name=>route.params[name],replace:mutate,goBack:mutate,popToTop:mutate};
    const host=standalone.default({navigation});
    const inner=host.type(host.props);
    assert.equal(inner.type,nativeScreen);
    const back=inner.type(inner.props).props.onBackKeyDown;
    assert.equal(back,stock);assert.equal(back(),'native');
    overlay.livePicker().close();
  }
  assert.equal(calls,2);assert.equal(changes,0);
  assert.equal(screen.status().errors,0);
  screen.uninstall();
});

test('All hosts the installer on one route and keeps native Circle after switching',async()=>{
  const {overlay,cache,context,products,adapter}=pickerHarness();
  const first=cache.views.find(v=>v.children.some(c=>c.name==='KFC all-heading'));
  const home={routeName:'Main',key:'home'};
  const grid={routeName:'StandaloneView',key:'grid',params:{link:'EMS_VIEW:'+first.id}};
  const nav={routes:[home,grid],index:1};
  const ref={state:{nav},dispatch(){throw Error('unexpected navigation');}};
  const callbacks=[];
  let selected,stock=0,back=0;
  const react={createElement(type,props){return {type,props};},
    cloneElement(el,props){return {props:{...el.props,...props}};},
    useState(v){return typeof v==='function'?[v(),()=>{}]:[selected||v,n=>selected=n];},
    useEffect(fn){callbacks.push(fn());}};
  const standalone={default({navigation}){
    return {props:{link:navigation.getParam('link'),onBackKeyDown(){stock++;}}};
  }};
  const dispatcher={executeActions(){throw Error('unexpected push');}};
  function req(i){
    if(i===2)return react;
    if(i===86)return {NavigationService:{navigatorRef:{current:ref}}};
  }
  req.s=606;req.m=new Array(1774);
  for (const i of [606,524,1105,1107,1533])req.m[i]=()=>{};
  req.c={606:{i:606},524:{i:524,exports:dispatcher},1533:{i:1533,exports:standalone}};
  context.__kfcStoreBgsAdapterV1={armVisualOnly(){}};
  assert.ok(adapter.confirmDetailViewsInExperience(cache));
  for (const name of ['search-back-adapter','navigation-adapter'])
    vm.runInContext(fs.readFileSync(path.join(__dirname,'../client/apps/store-rnps-js-hook',name+'.js'),'utf8'),context);
  const screen=context.__kfcStoreSearchBackAdapterV1,router=context.__kfcStoreNavigationAdapterV1;
  for(const hook of [screen,router])assert.ok(hook.armVisualOnly() && hook.captureVisualLoader(req));
  const host=standalone.default({navigation:{state:grid,getParam:key=>grid.params[key],goBack(){back++;}}});
  host.type(host.props);
  dispatcher.executeActions([{type:'NAVIGATE',targetType:'PRODUCT',target:products[0].id}]);
  assert.equal(selected,overlay.detailViewId(products[0].id));
  const packageHost=host.type(host.props);
  const inner=packageHost.type(packageHost.props);
  const el=inner.type(inner.props);
  await new Promise(resolve=>setImmediate(resolve));
  const m=overlay.livePicker();
  assert.equal(m.id,selected);
  m.press('row1');m.focus('cursor8');m.focus('cursor9');m.focus('edition');
  const initial=m.state('range').text;
  await m.press('edition');
  assert.equal(m.state('platform').text,'PS4');
  assert.equal(m.state('range').hidden,true);
  await m.press('edition');
  assert.equal(m.state('range').text,initial);
  assert.match(m.state('total').text,/^2 of 36/);
  assert.equal(nav.routes.length,2);
  assert.equal(grid.params.link,'EMS_VIEW:'+first.id);
  el.props.onBackKeyDown();
  assert.equal(stock,1);assert.equal(back,0);
  callbacks.reverse().forEach(f=>f && f());
  router.uninstall();screen.uninstall();
});

test('one-row scrolling reaches the last package, clamps both ends and submits the correct ID',async()=>{
  const {overlay,products,server}=pickerHarness();
  const id=overlay.detailViewId(products[0].id);
  const m=overlay.openPicker(id);
  await m.start();
  const stops=overlay.pickerRoute(id).view.children.filter(c=>c.name.startsWith('KFC pick-cursor'));
  assert.equal(stops.length,36);
  for(let i=0;i<36;i++){
    assert.ok(stops[i].attributes.isFocusable);
    if(i)assert.ok(stops[i].offsetY>=stops[i-1].offsetY+stops[i-1].height);
    m.focus('cursor'+i);
    assert.equal(m.state('range').text,'Package '+(i+1)+' of 36');
    assert.match(m.state('panel'+Math.min(i,7)).url,/focus\.png$/);
  }
  m.focus('cursor36');
  assert.equal(m.state('range').text,'Package 36 of 36');
  m.press('cursor35');
  m.focus('install');
  assert.match(m.state('range').text,/29.*36 of 36/);
  for(let i=35;i>=0;i--)m.focus('cursor'+i);
  m.focus('install');
  assert.match(m.state('range').text,/1.*8 of 36/);
  const rows=overlay.pickerRoute(id).group.rows;
  await m.press('install');
  assert.deepEqual(server.calls.at(-1).selected,[rows[0].id,rows[35].id]);
  m.close();
});

function timedPicker() {
  const h=pickerHarness();
  const timers=new Map();
  let next=0, now=1000;
  h.context.Date={now:()=>now};
  h.context.setTimeout=(fn,ms)=>{timers.set(++next,{fn,ms});return next;};
  h.context.clearTimeout=id=>timers.delete(id);
  const model=h.overlay.openPicker(h.overlay.detailViewId(h.products[0].id));
  const tick=async ms=>{
    assert.equal(timers.size,1);
    const [id,task]=timers.entries().next().value;
    assert.equal(task.ms,ms);timers.delete(id);now+=ms;task.fn();
    await new Promise(resolve=>setImmediate(resolve));
  };
  return {...h,timers,tick,model};
}

test('NAS bytes update only progress subscribers, preserve list position and follow the next package',async()=>{
  const {server,model:m,products,timers,tick,overlay}=timedPicker();
  const [base,update]=products;
  const view=overlay.pickerRoute(m.id).view;
  assert.ok(!view.children.some(c=>/Scroll up|Scroll down/.test(c.attributes.text)));
  await m.start();
  assert.equal(timers.size,0);
  m.press('row1');
  await m.press('install');
  assert.ok(m.state('meter').hidden);
  m.focus('cursor8');m.focus('install');m.press('row2');
  const initial=m.state('range').text;
  let list=0,bar=0;
  m.subscribe(()=>list++,'row2');m.subscribe(()=>bar++,'meter');
  const job={phase:'installing',bytes:4500000000,total:9000000000};
  server.progress={[base.id]:job,[update.id]:{phase:'queued'}};
  await tick(250);
  assert.equal(m.state('meter').meter,50);
  assert.match(m.state('status').text,/Base game.*50%/);
  assert.match(m.state('caption').text,/4.19 GiB.*8.38 GiB/);
  job.bytes+=90000000;await tick(1000);
  assert.equal(m.state('meter').meter,51);
  assert.equal(list,1);assert.equal(bar,3);
  assert.ok(!m.state('status').text.includes('MiB/s'));
  await tick(1000);assert.equal(bar,3);
  assert.match(m.state('status').text,/42\.9 MiB\/s/);
  for(let n=0;n<2;n++)await tick(1000);
  await tick(1000);assert.equal(bar,3);
  assert.match(m.state('status').text,/0.0 MiB\/s/);
  await tick(1000);assert.equal(bar,3);
  assert.equal(m.state('range').text,initial);assert.ok(m.state('row2').checked);
  job.bytes=job.total;await tick(1000);
  assert.equal(m.state('meter').meter,100);assert.match(m.state('status').text,/Finalizing/);
  assert.match(m.state('row0').text,/Queued/);
  job.phase='completed';
  server.progress[update.id]={phase:'installing',bytes:3,total:10};
  await tick(1000);assert.match(m.state('status').text,/Update.*30%/);
  assert.ok(!m.state('status').text.includes('MiB/s'));
  server.progress[update.id].phase='completed';
  await tick(1000);assert.equal(timers.size,0);
  assert.ok(m.state('meter').hidden);assert.match(m.state('status').text,/complete/);
  assert.equal(server.calls.filter(r=>r.selected).length,1);
  m.close();
});

test('reopening on a queued install handles polling outages, direct storage and PS5 handoff',async()=>{
  const {server,model:m,products,timers,tick}=timedPicker();
  const id=products[0].id;
  server.states[id]='queued';
  await m.start();
  server.poll=async()=>{throw Error('offline')};
  await tick(250);
  assert.match(m.state('status').text,/unavailable/);
  server.poll=null;
  server.progress={[id]:{phase:'installing',bytes:0,total:100,direct:true}};
  await tick(3000);assert.ok(m.state('meter').hidden);
  server.progress[id].phase='submitted';
  await tick(1000);
  assert.equal(m.state('status').text,'Added to Downloads');
  assert.equal(timers.size,0);assert.ok(m.state('row0').disabled);
  m.close();
});

test('leaving or switching editions discards stale progress and never resubmits on failure',async()=>{
  const {server,model:m,products,timers,tick}=timedPicker();
  const id=products[0].id;
  server.states[id]='queued';
  await m.start();m.pause();assert.equal(timers.size,0);
  m.resume();await new Promise(resolve=>setImmediate(resolve));
  let release;
  server.poll=()=>new Promise(resolve=>{release=resolve;});
  await tick(250);
  await m.press('edition');
  release({status:200,json:async()=>({progress:{[id]:{phase:'installing',bytes:3,total:10}}})});
  await new Promise(resolve=>setImmediate(resolve));
  assert.ok(m.state('meter').hidden);assert.equal(timers.size,0);
  server.poll=null;
  await m.press('edition');
  server.states[id]='available';server.progress={[id]:{phase:'failed'}};
  await tick(250);
  assert.match(m.state('status').text,/failed/);assert.equal(m.state('row0').disabled,false);
  assert.equal(server.calls.filter(r=>r.selected).length,0);
  server.states[id]='queued';await m.press('refresh');
  assert.equal(timers.size,1);m.close();assert.equal(timers.size,0);
});

test('installer button reflects queue state, finalization, handoff and completion',async()=>{
  const {model:m,server,products,tick}=timedPicker();
  const id=products.at(-1).id;
  await m.start();await m.press('edition');
  assert.equal(m.state('install').text,'Install selected');
  m.press('cursor0');assert.equal(m.state('install').text,'Select packages');
  m.press('cursor0');await m.press('install');
  assert.equal(m.state('install').text,'Queued');
  const job={phase:'installing',bytes:30,total:100};
  server.progress={[id]:job};
  await tick(250);
  assert.equal(m.state('install').text,'Installing');
  assert.equal(m.state('install').disabled,true);
  m.press('install');
  job.bytes=100;await tick(1000);
  assert.equal(m.state('install').text,'Finalizing');
  job.phase='completed';await tick(1000);
  assert.equal(m.state('install').text,'Installed');
  assert.equal(m.state('install').disabled,true);
  assert.equal(server.calls.filter(r=>r.selected).length,1);
  m.close();
});

test('rate, byte and focus changes leave the bar alone; a new transfer clears the previous backing image',async()=>{
  const {server,model:m,products,timers,tick}=timedPicker();
  await m.start();m.press('row1');await m.press('install');
  let bar=0,back=0,details=0;
  m.subscribe(()=>bar++,'meter');m.subscribe(()=>back++,'meterBack');
  m.subscribe(()=>details++,'caption');
  const job={phase:'installing',bytes:99000000,total:100000000};
  server.progress={[products[0].id]:job,[products[1].id]:{phase:'queued'}};
  await tick(250);
  m.meterLoaded(99);
  assert.equal(m.state('meterBack').meter,99);
  m.focus('cursor9');job.bytes+=100000;await tick(1000);
  assert.deepEqual([bar,back,details],[2,2,3]);
  job.phase='completed';
  server.progress[products[1].id]={phase:'installing',bytes:3,total:10};
  await tick(1000);
  assert.equal(m.state('meter').meter,30);
  assert.ok(m.state('meterBack').hidden);
  m.meterLoaded(99);
  assert.ok(m.state('meterBack').hidden);
  assert.equal(timers.size,2);
  m.close();assert.equal(timers.size,0);
});

test('bursty queue snapshots report a time-weighted transfer rate and reset on a counter rollback',async()=>{
  const {model:m,products,server,tick}=timedPicker();
  const job={phase:'installing',bytes:0,total:5000*1048576};
  server.states[products[0].id]='queued';server.progress={[products[0].id]:job};
  await m.start();await tick(250);
  for(const delta of [0,194,0,194]){
    job.bytes+=delta*1048576;await tick(1000);
  }
  assert.match(m.state('status').text,/97\.0 MiB\/s/);
  job.bytes=1024;await tick(1000);
  assert.ok(!m.state('status').text.includes('MiB/s'));
  m.close();
});

test('one uninstalled game and 29 equal-size add-ons stay independently selectable',async()=>{
  const packages=Array.from({length:30},(_,n)=>({
    title_id:'PPSA12345', title_name:n?'Test game — Add-on '+n:'Test game',
    path:'/mnt/usb0/test-'+n+'.pkg',pkg_type:n?'dlc':'base',
    file_size:n?729738:60380785284, app_version:'1.00',can_install:true,has_icon:!n
  }));
  const safe=buildStoreSnapshot({version:1,drives:[{id:'usb0',path:'/mnt/usb0'}],packages},
    'http://127.0.0.1:8844').visual;
  safe.nativeStoreLayoutV2=require('../backend/src/native-store-original').originalPreset().layout;
  delete safe.nativeStoreLayout;
  const {products,overlay,server}=pickerHarness(safe);
  const base=products.find(p=>p.packageKind==='base');
  const m=overlay.openPicker(overlay.detailViewId(base.id));
  await m.start();
  assert.match(m.state('total').text,/1 of 30/);
  const rows=overlay.pickerRoute(m.id).group.rows;
  assert.equal(new Set(rows.map(p=>p.id)).size,30);
  for(let i=1;i<30;i++){
    m.focus('cursor'+i);
    assert.equal(m.state('cursor'+i).disabled,false);
    m.press('cursor'+i);
    assert.equal(m.state('row'+Math.min(i,7)).checked,true);
  }
  assert.match(m.state('total').text,/30 of 30/);
  m.press('cursor29');m.focus('cursor0');m.press('cursor0');
  assert.equal(m.state('install').text,'Select base game');
  assert.ok(m.state('install').disabled);
  m.press('cursor0');await m.press('install');
  // The UI submits in click order. The queue then orders base before add-ons.
  assert.deepEqual(server.calls.at(-1).selected.slice().sort(),Array.from(rows.slice(0,29),p=>p.id).sort());
  m.close();
});
