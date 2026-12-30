const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function fixture(lazy=false) {
  const origin = 'http://127.0.0.1:4178';
  const products = Array.from({length: 65}, (_, i) => ({
    id: 'KF0000-KFCB00000_00-' + i.toString(16).padStart(16, '0').toUpperCase(),
    media: {images: [{type: 'MASTER', url: origin + '/api/art/game' + i + '.cover.png'},
      {type: 'GAMEHUB_COVER_ART', url: origin + '/api/art/cover' + i + '.cover.png'}]}
  }));
  const byId = new Map(products.map(p => [p.id, p]));
  let fallback = true;
  const timers=[];
  const context = vm.createContext({setTimeout(fn,ms) { timers.push({fn,ms}); return timers.length; },
    clearTimeout(n) { timers[n-1].cancelled=true; },
    __kfcStoreFetchAdapterV1: {status: () => ({installed: true}),
      isSyntheticProductId: id => byId.has(id),
      syntheticProductDetail: id => byId.get(id),
      syntheticCategoryPage: () => ({products})},
    KfcFullOverlay: {status: () => ({active: true, localFallback: fallback})},
    __kfcStoreBgsAdapterV1: {armVisualOnly() {}}});
  // Deliberately do not install a diagnostics object: release builds need art.
  vm.runInContext(fs.readFileSync(path.join(__dirname, 'image-adapter.js'), 'utf8'), context);
  const adapter = context.__kfcStoreImageAdapterV1;
  assert.equal(adapter.armVisualOnly({origin, categoryId: 'local'}), true);
  const react = {createElement(type, props, child) { return {type, props, child, receiver: this}; },
    cloneElement() {}, isValidElement() {}};
  const originalCreate = react.createElement;
  const exports = {getNetworkImageURL: () => 'native', getBoxArtUrl: () => 'native'};
  function req() {}
  req.s = 606; req.m = new Array(1774);
  for (const id of [606, 529, 1105, 1107]) req.m[id] = function() {};
  req.c = {606: {i: 606}, 529: {i: 529, exports}, 42: {i: 42, exports: react}};
  if (lazy) {
    delete req.c[529];
    req.m[529]=m=>{ m.exports=exports; };
  }
  assert.equal(adapter.captureVisualLoader(req), true);
  const type = {type: {render: function m() {}}};
  return {adapter, react, originalCreate, products, type, byId, req, timers, exports,
    fallback(value) { fallback = value; }};
}

test('release builds hydrate recycled tiles past 30 items and on return without diagnostic hooks', () => {
  const {adapter, react, originalCreate, products, type} = fixture();
  const pressed = () => 7, symbol = Symbol('retained');
  let previousMedia;
  for (const product of products.concat(products.slice(0, 30))) {
    const props = Object.freeze({name: product.id, media: null,
      isLoadingTileData: true, showLoading: true, onPress: pressed, [symbol]: 9});
    const element = react.createElement(type, props, 'child');
    assert.notEqual(element.props, props);
    assert.equal(element.props.media.uri, product.media.images[1].url);
    assert.equal(element.props.media.pixelDensity, 2);
    assert.notEqual(element.props.media, previousMedia);
    if (previousMedia) assert.notEqual(element.props.media.onLoad, previousMedia.onLoad);
    previousMedia = element.props.media;
    element.props.media.onLoad();
    assert.equal(element.props.isLoadingTileData, false);
    assert.equal(element.props.showLoading, false);
    assert.equal(element.props.onPress, pressed);
    assert.equal(element.props[symbol], 9);
    assert.equal(element.receiver, react);
    assert.equal(element.child, 'child');
    assert.equal(props.media, null);
  }
  assert.equal(adapter.status().mediaLoaded, 95);
  adapter.uninstall();
  assert.equal(react.createElement, originalCreate);
});

test('tile recovery preserves native media and rejects unknown products, URLs and contexts', () => {
  const f = fixture(), {react, products, type} = f;
  const media = {uri: products[0].media.images[0].url, onLoad() {}, timeout: {value: 5}};
  const props = {name: products[0].id, isLoadingTileData: true, showLoading: true, media};
  assert.equal(react.createElement(type, props).props.media, media);
  for (const changed of [{name: 'Unknown'}, {name: 0}, {isLoadingTileData: false}]) {
    const candidate = {...props, ...changed};
    assert.equal(react.createElement(type, candidate).props, candidate);
  }
  assert.equal(react.createElement('Image', props).props, props);
  f.fallback(false);
  assert.equal(react.createElement(type, props).props, props);
  f.fallback(true);
  let reads = 0;
  const accessor = {...props};
  Object.defineProperty(accessor, 'media', {get() { reads++; return media; }});
  assert.equal(react.createElement(type, accessor).props, accessor);
  assert.equal(reads, 0);
  // Even a catalog-shaped product cannot introduce an unlisted or foreign URL.
  f.byId.set(products[0].id, {...products[0], media: {images: [
    {url: 'http://example.invalid/api/art/cover.png'}]}});
  assert.equal(react.createElement(type, {...props, media: null}).props.showLoading, true);
  f.byId.set(products[0].id, products[1]);
  assert.equal(react.createElement(type, props).props, props);
  const foreignWrapper = () => {};
  react.createElement = foreignWrapper;
  f.adapter.uninstall();
  assert.equal(react.createElement, foreignWrapper);
});

test('Original switches a single hero on focus and retries a failed shelf with its raw cover', () => {
  const origin = 'http://127.0.0.1:8844';
  const base = [1,2,3].map(i => origin+'/api/art/pkgmgr-'+String(i).repeat(24)+'.png');
  const products = base.map((url,i)=>({id:String(i),media:{images:[{url}]}}));
  const pending=[];
  const slides = base.map((url,i)=>({zone:String(i).repeat(36),stage:url+'?v=21&original=stage',
    thumb:url+'?v=21&original=tile&slide='+(i+1),label:'Title '+i}));
  const context = vm.createContext({setTimeout(fn,ms){if(ms===0)pending.push(fn);return 1;},clearTimeout(){},
    __kfcStoreFetchAdapterV1:{status:()=>({installed:true}),isSyntheticProductId:()=>true,
      syntheticCategoryPage:()=>({products})},
    __kfcStoreBgsAdapterV1:{armVisualOnly(){}},
    KfcFullOverlay:{originalHighlights:()=>slides}});
  vm.runInContext(fs.readFileSync(path.join(__dirname,'image-adapter.js'),'utf8'),context);
  const adapter=context.__kfcStoreImageAdapterV1;
  assert.equal(adapter.armVisualOnly({origin,categoryId:'local'}),true);
  let state,cleanup;
  const Fragment = Symbol('Fragment');
  const react={Fragment,createElement(type,props){return {type,props};},
    cloneElement(el,props){return {type:el.type,props:{...el.props,...props}};},isValidElement(){},
    useState(value){if(state===undefined)state=value;return [state,v=>{state=v;}];},
    useEffect(fn){if (!cleanup)cleanup=fn() || (()=>{});}};
  const urls={getNetworkImageURL:()=>null,getBoxArtUrl:()=>null};
  function req(){}
  req.s=606;req.m=new Array(1774);
  for(const id of [606,529,1105,1107])req.m[id]=function(){};
  const jsx = (type,props,key)=>({type,props,key});
  const rt={jsx,jsxs:jsx,Fragment};
  const clone=react.cloneElement;
  req.c={35:{i:35,exports:rt},606:{i:606},529:{i:529,exports:urls},42:{i:42,exports:react}};
  assert.equal(adapter.captureVisualLoader(req),true);
  const hero=react.createElement('Image',{source:{uri:slides[0].stage}});
  const render=()=>hero.type(hero.props).props;
  assert.equal(render().source.uri,slides[0].stage);
  let called=0;
  for(const i of [2,1,0,2]) {
    const input=Object.freeze({imageUrl:slides[i].thumb,onFocus(){called++; return 12;}});
    const el=react.createElement('Thumbnail',input);
    assert.equal(el.props.onFocus(),12);
    assert.equal(render().source.uri,slides[i].stage);
    assert.equal(render().key,slides[i].stage);
  }
  assert.equal(called,4);
  const parent=react.createElement('Touchable',{onFocus(){called++;}},
    {props:{children:{props:{source:{uri:slides[1].thumb}}}}});
  parent.props.onFocus();
  assert.equal(called,5);
  assert.equal(render().source.uri,slides[1].stage);
  const row=react.createElement('Row',{onFocus(){},children:slides.map(s=>({props:{imageUrl:s.thumb}}))});
  row.props.onFocus();
  assert.equal(render().source.uri,slides[1].stage);
  assert.equal(adapter.status().parents,1);
  const owner=react.createElement('Touchable',{onFocus(){},emsComponent:{telemetryData:{emsZoneId:slides[0].zone}}});
  owner.props.onFocus();
  assert.equal(render().source.uri,slides[0].stage);
  assert.equal(adapter.status().parents,2);
  assert.equal(adapter.status().jsxHooks,2);
  const focus=rt.jsxs('Pressable',{onFocus(){return 42;},emsComponent:{zoneId:slides[2].zone}},'unchanged');
  assert.equal(focus.key,'unchanged');
  assert.equal(focus.props.onFocus(),42);
  assert.equal(render().source.uri,slides[2].stage);
  const cloned=react.cloneElement({type:'Button',props:{component:{zoneId:slides[1].zone}}},{onFocus(){return 43;}});
  assert.equal(cloned.props.onFocus({nativeEvent:{focused:false}}),43);
  assert.equal(render().source.uri,slides[2].stage);
  cloned.props.onFocus({nativeEvent:{focused:true}});
  assert.equal(render().source.uri,slides[1].stage);
  assert.equal(adapter.status().cloneBinds,1);
  const parentProps={focusedZoneId:slides[0].zone,account:'hidden'};
  Object.defineProperty(parentProps,'onFocus',{get(){throw Error('accessor read');}});
  react.__SECRET_INTERNALS_DO_NOT_USE_OR_YOU_WILL_BE_FIRED={
    ReactCurrentOwner:{current:{pendingProps:{style:{}},return:{memoizedProps:parentProps}}}};
  react.createElement('Image',{source:{uri:slides[0].thumb}});
  pending.splice(0).forEach(fn=>fn());
  assert.equal(render().source.uri,slides[0].stage);
  assert.match(adapter.status().carouselPath,/focusedZoneId/);
  assert.doesNotMatch(adapter.status().carouselPath,/hidden|account/);
  assert.equal(adapter.status().errors,0);
  delete react.__SECRET_INTERNALS_DO_NOT_USE_OR_YOU_WILL_BE_FIRED;
  rt.jsx('Row',{focusedZoneId:slides[1].zone});
  rt.jsx('Row',{focusedComponentId:slides[2].zone});
  pending.splice(0).forEach(fn=>fn());
  assert.equal(render().source.uri,slides[2].stage);
  cleanup(); cleanup=null;state=undefined;
  const square=base[1]+'?v=21&original=square';
  const el=react.createElement('Image',{source:{uri:square}});
  const first=el.type(el.props).props;
  first.onError();
  assert.equal(el.type(el.props).props.source.uri,base[1]);
  assert.equal(adapter.status().shelfRetries,1);
  const picker=origin+'/api/art/picker/';
  for(const file of ['meter-off.png','meter-hold.png','meter-0.png','meter-25.png','meter-100.png',
      'row-0-focus.png','row-7-selected.png','row-4-normal.png','row-3-muted.png','row-1-empty.png'])
    assert.equal(urls.getNetworkImageURL(picker+file),picker+file);
  for(const file of ['meter-101.png','meter-01.png','row-8-selected.png','row-0-muted.png?extra','../meter-50.png'])
    assert.equal(urls.getNetworkImageURL(picker+file),null);
  assert.equal(urls.getNetworkImageURL('https://example.invalid/api/art/picker/meter-50.png'),null);
  assert.equal(urls.getNetworkImageURL(square),square);
  assert.equal(urls.getNetworkImageURL(square+'&other=1'),null);
  assert.equal(urls.getNetworkImageURL(square.replace(origin,'https://example.invalid')),null);
  adapter.uninstall();
  assert.equal(react.cloneElement,clone);
  assert.equal(rt.jsx,jsx);
  assert.equal(rt.jsxs,jsx);
});

test('a recycled loading tile uses the named product even with stale product and media', () => {
  const {react,products,type}=fixture();
  const before=products[0], current=products[44];
  const props={name:current.id,product:before,isLoadingTileData:false,showLoading:true,
    media:{uri:before.media.images[1].url}};
  const next=react.createElement(type,props);
  assert.equal(next.props.media.uri,current.media.images[1].url);
  assert.equal(next.props.showLoading,false);
  assert.equal(props.media.uri,before.media.images[1].url);
  const empty=react.createElement(type,{...props,media:{},product:{id:current.id}});
  assert.equal(empty.props.media.uri,current.media.images[1].url);
});

test('standalone All grid retains tile recovery after the loader deadline with a lazy URL helper', () => {
  const {adapter,react,req,timers,products,type,exports}=fixture(true);
  adapter.finishBundle();
  const expiry=timers.find(timer=>timer.ms===2000);
  assert.equal(expiry.cancelled,true);
  expiry.fn(); // Simulate the race where the callback was already queued.
  assert.equal(adapter.status().state,2);
  assert.equal(adapter.status().renderReady,true);
  for(const p of products.slice(30).concat(products.slice(0,30))){
    const tile=react.createElement(type,{name:p.id,media:null,isLoadingTileData:true,showLoading:true});
    assert.equal(tile.props.media.uri,p.media.images[1].url);
    assert.equal(tile.props.showLoading,false);
    tile.props.media.onLoad();
  }
  assert.equal(adapter.status().mediaLoaded,65);
  req.m[529]({}, {}, req);
  assert.equal(adapter.status().state,3);
  const url=products[32].media.images[1].url;
  assert.equal(exports.getNetworkImageURL(url),url);
  adapter.uninstall();
  assert.equal(adapter.status().renderReady,false);
  assert.equal(exports.getNetworkImageURL(url),'native');
});
