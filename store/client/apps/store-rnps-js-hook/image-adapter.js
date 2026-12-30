/* Opt-in image URL shim for NPXS40047 OTA module #529. The stock helper
 * sends unknown image hosts through Sony's remote image proxy, which cannot
 * reach a private LAN address. Only artwork already present in the installed
 * KFC projection and served by the pinned LAN art routes bypasses that proxy.
 * Evaluation alone changes nothing. No download or install path is touched.
 */
(function (root) {
  'use strict';

  var slot = '__kfcStoreImageAdapterV1';
  if (!root || root[slot]) return;

  var otaSha256 = '88dedcf23c9ad601a65ba4e7aabcee8b10ad5c1abef0751dba48261e534f31fb';
  var maxArmMs = 2000;
  var configuredOrigin = null;
  var pkgmgrArt = /^\/api\/art\/(?:pkgmgr-[a-f0-9]{24}|kfc-placeholder-v1)\.png$/;
  var packageArt = /^\/api\/art\/[A-Za-z0-9_-]{3,80}\.(?:cover|hero)\.(?:png|jpe?g|webp)$/;
  var metadataArt = /^\/api\/metadata-art\/[A-Za-z0-9_-]{3,80}\.(?:cover|hero)\.(?:png|jpe?g|webp)$/;
  var enrichedArt = /^\/api\/enriched-art\/[a-f0-9]{64}-(?:512x512|1920x1080)\.png$/;
  var campaignArt = /^\/api\/campaign-art\/[a-z0-9][a-z0-9-]{0,60}-[a-f0-9]{16}-(?:hero|feature|thumbnail|panel|browse)\.png$/;
  var campaignArtV2 = /^\/api\/campaign-art\/[a-z0-9][a-z0-9-]{0,41}-[a-f0-9]{16}-[0-9]{3,4}x[0-9]{3,4}-v2-[a-f0-9]{16}\.png$/;
  var campaignSizes = [
    '1920x1080', '1920x658', '1920x418', '1576x600', '1576x360',
    '1576x300', '877x658', '772x579', '772x294', '520x280',
    '520x200', '504x504', '424x127', '418x418', '370x555',
    '370x370', '370x209', '236x236', '236x133'
  ];
  // 0 idle, 1 armed, 2 factory captured, 3 ready, 4 missed,
  // 5 expired, 6 unsupported shape, 7 stopped, 8 factory failed.
  var state = 0;
  // 0 none, 1 verified active HBC digest, 2 OTA loader shape only.
  var gateMode = 0;
  var allowed = null;
  var allowedCount = 0;
  var moduleTable = null;
  var originalFactory = null;
  var factoryShim = null;
  var exportObject = null;
  var originalNetwork = null;
  var originalBoxArt = null;
  var wrappedNetwork = null;
  var wrappedBoxArt = null;
  var timer = null;
  var captures = 0;
  var networkBypass = 0;
  var boxArtBypass = 0;
  var delegatedCalls = 0;
  var errors = 0;


  var renderRequire = null;
  var renderHooks = [];
  var recoveredTiles = 0, suppliedMedia = 0, mediaLoaded = 0, mediaFailed = 0;
  function valueOf(object, name) {
    if (!object || (typeof object !== 'object' && typeof object !== 'function')) return null;
    var descriptor = Object.getOwnPropertyDescriptor(object, name);
    return descriptor && own(descriptor, 'value') ? descriptor.value : null;
  }
  function isLoadingTile(type) {
    // Observed tile wrapper in the already-validated 606/1774 Store bundle.
    // Do not apply this workaround to arbitrary image components.
    if (!type || typeof type !== 'object') return false;
    var inner = valueOf(type, 'render') || valueOf(type, 'type');
    if (!inner || typeof inner !== 'object') return false;
    var leaf = valueOf(inner, 'render') || valueOf(inner, 'type');
    return typeof leaf === 'function' &&
      (valueOf(leaf, 'displayName') || valueOf(leaf, 'name')) === 'm';
  }
  // Some standalone grid screens never import the optional URL helper.
  // State 2 already has a validated loader and the local artwork allowlist.
  function renderReady() { return state === 2 || state === 3; }
  function recoverLoadedTile(type, props) {
    if (!renderReady()) return props;
    if (valueOf(props,'isLoadingTileData') !== true && valueOf(props,'showLoading') !== true) return props;
    if (!isLoadingTile(type)) {
      // The memoized component's minified name may change across builds.
      if (typeof type !== 'object' || typeof valueOf(props,'name') !== 'string' ||
          typeof valueOf(props,'onFocus') !== 'function' || typeof valueOf(props,'onPress') !== 'function' ||
          typeof valueOf(props,'onBlur') !== 'function' || !own(props,'isLoadingTileData') ||
          !own(props,'showLoading') || !own(props,'media')) return props;
      wrapperTiles = bump(wrapperTiles);
    }
    try {
      var full = root.KfcFullOverlay, adapter = root.__kfcStoreFetchAdapterV1;
      if (!full || typeof full.status !== 'function' || !adapter || !adapter.status().installed) return props;
      var fullState = full.status();
      if (!fullState.active || !fullState.localFallback) return props;
      var product = valueOf(props, 'product') || valueOf(valueOf(props, 'sku'), 'product');
      var id = valueOf(product, 'id');
      var current = valueOf(props, 'name');
      if (typeof id !== 'string' || !adapter.isSyntheticProductId(id) ||
          (current !== id && typeof current === 'string' && adapter.isSyntheticProductId(current)) ||
          !Array.isArray(valueOf(valueOf(product, 'media'), 'images'))) {
        // The tile name is the exact synthetic catalog ID, not its title or
        // grid position. Re-resolve each render so recycled tiles get new art.
        id = typeof current === 'string' && adapter.isSyntheticProductId(current) ? current : id;
        if (typeof id !== 'string' || !adapter.isSyntheticProductId(id) ||
            typeof adapter.syntheticProductDetail !== 'function') return props;
        product = adapter.syntheticProductDetail(id);
        if (valueOf(product, 'id') !== id) return props;
      }
      var images = valueOf(valueOf(product, 'media'), 'images');
      var selected = null, priority = -1;
      if (Array.isArray(images)) images.forEach(function (image) {
        if (!allowedArt(valueOf(image, 'url'))) return;
        var kind = valueOf(image, 'type');
        var rank = kind === 'GAMEHUB_COVER_ART' ? 2 : kind === 'MASTER' ? 1 : 0;
        if (rank > priority) { selected = image; priority = rank; }
      });
      if (!selected) return props;
      var media = valueOf(props, 'media'), uri = valueOf(media, 'uri');
      var copy = {}, supplyMedia = !media || !uri ||
        (allowedArt(uri) && !images.some(function (img) { return valueOf(img,'url') === uri; }));
      // Never overwrite accessors or mutate props/handlers owned by React.
      var mediaDescriptor = Object.getOwnPropertyDescriptor(props, 'media');
      if (mediaDescriptor && !own(mediaDescriptor, 'value')) return props;
      if (!supplyMedia && valueOf(props,'isLoadingTileData') !== true) return props;
      var keys = Object.getOwnPropertyNames(props);
      if (typeof Object.getOwnPropertySymbols === 'function') keys = keys.concat(Object.getOwnPropertySymbols(props));
      keys.forEach(function (key) {
        if (key !== 'isLoadingTileData' && key !== 'showLoading' && !(key === 'media' && supplyMedia))
          Object.defineProperty(copy, key, Object.getOwnPropertyDescriptor(props, key));
      });
      copy.isLoadingTileData = false;
      copy.showLoading = false;
      if (supplyMedia) {
        // Native tiles consume media.uri, not the catalog's media.images or
        // image.url. Fresh callbacks must not retain another tile's lifecycle.
        copy.media = {uri: valueOf(selected, 'url'), pixelDensity: 2,
          onLoad: function () { mediaLoaded = bump(mediaLoaded); },
          onError: function () { mediaFailed = bump(mediaFailed); }};
        suppliedMedia = bump(suppliedMedia);
      }
      recoveredTiles = bump(recoveredTiles);
      return copy;
    } catch (_) { return props; }
  }
  // One backdrop subscribes to thumbnail focus and unmounts with the row.
  var focusEvents = 0, focusOwners = 0, thumbCallbacks = 0, focusShape = '', thumbShape = '';
  // Only fixed field names are reported. Never capture field values.
  function shape(props) {
    var names = ['onFocus','onFocusIn','onFocusChange','onFocusChanged','onBlur','onPress',
      'onHighlight','isFocused','focused','hasFocus','name','id','componentId','zoneId','focusKey',
      'component','componentData','emsComponent','item','data','model','attributes','link',
      'imageUrl','media','source','children','style','ref','isHighlighted','onFocusWithin','onFocusEnter',
      'view','emsView','viewModel','viewData','viewId','categoryId','grid','gridData','products','actions',
      'text','label','title','accessibilityLabel','onClick','onActivate','onKeyDown','onButtonPress','focusedZoneId','focusedComponentId','focusedChild','onSelect','onAction','focusable','isFocusable','node','element','section','payload','content'];
    return names.filter(function (name) { return own(props,name); }).join(',');
  }
  var selectedThumb = '', listeners = [], focusedSlides = 0, shelfRetries = 0;
  var originalVariant = /^\/api\/art\/pkgmgr-[a-f0-9]{24}\.png\?v=21&original=(?:square|stage|tile|billboard|campaign|pair|duo|poster)(?:&slide=[1-6])?$/;
  function localVariant(url) {
    return (matchesRoute(url, originalVariant) ||
      matchesRoute(url, /^\/api\/art\/pkgmgr-[a-f0-9]{24}\.png\?v=22&original=poster$/)) &&
      allowed && own(allowed, url.split('?')[0]);
  }
  function sourceField(props) {
    var keys = ['imageUrl','uri','source','media','src'];
    for (var i=0; i<keys.length; i++) {
      var source = valueOf(props, keys[i]);
      if (!source) continue;
      var url = typeof source === 'string' ? source : valueOf(source,'uri');
      if (localVariant(url)) return {name:keys[i], nested:source !== url, url:url};
    }
    return null;
  }
  function activeSlides() {
    var overlay = root.KfcFullOverlay;
    if (!renderReady() || !overlay || typeof overlay.originalHighlights !== 'function') return null;
    return overlay.originalHighlights();
  }
  function selectSlide(thumb) {
    var slides = activeSlides();
    if (!slides || selectedThumb === thumb || !slides.some(function (x) { return x.thumb === thumb; })) return;
    selectedThumb = thumb;
    focusedSlides = bump(focusedSlides);
    listeners.slice().forEach(function (update) { update(thumb); });
  }
  function bindSlide(props, thumb) {
    var copy = Object.assign({},props);
    ['onFocus','onFocusIn','onFocusChange','onFocusChanged','onHighlight'].forEach(function (key) {
      var prior = valueOf(props,key);
      if (typeof prior !== 'function' && key !== 'onFocus') return;
      if (typeof prior === 'function') thumbCallbacks = bump(thumbCallbacks);
      copy[key] = function (event) {
        focusEvents = bump(focusEvents);
        var detail = valueOf(event,'nativeEvent') || event;
        if (event !== false && valueOf(detail,'focused') !== false &&
            valueOf(detail,'isFocused') !== false && valueOf(detail,'hasFocus') !== false) {
          focusEpoch++;
          selectSlide(thumb);
        }
        if (typeof prior === 'function') return Reflect.apply(prior,this,arguments);
      };
    });
    return copy;
  }

  function makeArtworkView(react, create) {
    if (typeof react.useState !== 'function' || typeof react.useEffect !== 'function') return null;
    return function OriginalArtwork(input) {
      var field = input.field, base = input.args[1], stage = input.stage;
      var current = react.useState(stage ? selectedThumb : '');
      var update = current[1], selected = current[0];
      react.useEffect(function () {
        if (!stage) return;
        listeners.push(update);
        update(selectedThumb);
        return function () { listeners = listeners.filter(function (fn) { return fn !== update; }); };
      }, [stage]);
      var url = field.url, props = Object.assign({}, base);
      if (stage) {
        stageRenders = bump(stageRenders);
        var slides = activeSlides();
        if (slides) slides.some(function (slide) {
          if (slide.thumb !== selected || !localVariant(slide.stage)) return false;
          url = slide.stage;
          if (props.altText) props.altText = slide.label;
          return true;
        });
      } else if (selected === url) {
        url = url.split('?')[0];
      } else {
        var failed = function () { shelfRetries = bump(shelfRetries); update(field.url); };
        props.onError = failed;
      }
      if (field.nested) {
        props[field.name] = Object.assign({}, base[field.name], {uri:url});
        if (!stage && selected !== field.url && typeof valueOf(base[field.name],'onError') === 'function')
          props[field.name].onError = failed;
      } else props[field.name] = url;
      // Discard the old image instance on a focus change. Its late onLoad
      // must not commit to the new thumbnail's surface.
      props.key = url;
      var args = input.args.slice();
      args[1] = props;
      return Reflect.apply(create,react,args);
    };
  }

  // Only register a live update when the complete local view is present.
  // Nested image props alone cannot keep controller targets in sync.
  var mounted = [], liveSorts = 0, sortFallbacks = 0, gridProps = 0;
  var viewProps = 0, stageRenders = 0, thumbBinds = 0, parentBinds = 0;
  var focusedProps = 0, wrapperTiles = 0, gridField = '', viewField = '';
  // Bind a complete All screen, or its separately rendered EMS components.
  // In split mode require the grid, heading and every action before consuming
  // a sort. No React state or instance references live in the catalog.
  var pieces = [], splitSorts = 0, sortMisses = 0, commits = 0;
  var libraryFields = ['view','emsView','viewData','data','item','model','component','content',
    'storeView','emsViewData','viewModel','viewDefinition','viewConfiguration',
    'componentData','emsComponent','componentModel','node','element','section','payload'];
  function libraryProp(props) {
    var overlay = root.KfcFullOverlay;
    if (!overlay || typeof overlay.libraryCategory !== 'function') return null;
    if (valueOf(props,'categoryId') && overlay.libraryCategory(valueOf(props,'categoryId'))) {
      gridProps = bump(gridProps);
      gridField = 'categoryId';
    }
    for (var i=0; i<libraryFields.length; i++) {
      var field = libraryFields[i], view = valueOf(props,field);
      if (!view || typeof view !== 'object') continue;
      var type = valueOf(view,'componentType');
      if (type === 'GRID' || type === 'SIMPLE-TEXT') {
        var part = overlay.libraryPart && overlay.libraryPart(valueOf(view,'zoneId'),type);
        if (!part) continue;
        if (part.index === 0) {
          if (valueOf(valueOf(view,'attributes'),'categoryId') !== part.categoryId) continue;
          gridProps = bump(gridProps);
          gridField = field;
        }
        return {field:field,index:part.index,id:part.route,zone:valueOf(view,'zoneId')};
      }
      var id = valueOf(view,'id');
      if (typeof id !== 'string') continue;
      var children = valueOf(view,'children');
      if (!Array.isArray(children) || !children.length) continue;
      var category = valueOf(valueOf(children[0],'attributes'),'categoryId');
      if (!category || !overlay.libraryCategory(category)) continue;
      var known = overlay.libraryView(id);
      if (!known || known.children[0].attributes.categoryId !== category) continue;
      viewProps = bump(viewProps);
      viewField = field;
      return {field:field,index:-1,id:id,zone:id};
    }
    return null;
  }
  function makeLibraryView(react,create) {
    if (typeof react.useState !== 'function' || typeof react.useEffect !== 'function') return null;
    return function LocalLibrary(input) {
      var binding = input.binding, props = input.args[1], base = props[binding.field];
      var pair = react.useState(null), next = pair[0], update = pair[1];
      react.useEffect(function () {
        var entry = {id:binding.id,index:binding.index,update:update};
        if (entry.index < 0) mounted.push(entry);
        else pieces.push(entry);
        return function () {
          if (entry.index < 0) mounted = mounted.filter(function (x) {return x !== entry;});
          else pieces = pieces.filter(function (x) {return x !== entry;});
        };
      },[binding.zone]);
      var args = input.args;
      if (next && renderReady()) {
        args = args.slice();
        args[1] = Object.assign({},props);
        var part = binding.index < 0 ? {children:next.children} : next.children[binding.index];
        args[1][binding.field] = Object.assign({},base,part);
        if (binding.index > 1) args[1] = bindSortPress(args[1]);
        // Only recreate the grid when the category changes. Retain the
        // focused control, its element key, and the screen's route.
        if (binding.index === 0) {
          if (input.jsx) args[2] = part.zoneId;
          else args[1].key = part.zoneId;
        }
        commits = bump(commits);
      }
      if (!next && binding.index > 1 && typeof valueOf(props,'onPress') === 'function') {
        args = args.slice();
        args[1] = bindSortPress(props);
      }
      return Reflect.apply(input.factory || create,react,args);
    };
  }
  function traceSort(stage,props) {
    var diag = root.__kfcStoreDiagnosticsV1;
    if (diag && diag.sort) diag.sort(stage,props && shape(props));
  }
  function sortScreen(target) {
    var screen = root.__kfcStoreSearchBackAdapterV1;
    if (screen && screen.sortLibrary && screen.sortLibrary(target)) return true;
    sortFallbacks = bump(sortFallbacks);
    traceSort('fallback');
    return false;
  }
  function sortLibrary(target) {
    var overlay = root.KfcFullOverlay;
    if (!renderReady() || !overlay || typeof overlay.librarySort !== 'function' ||
        typeof target !== 'string') return false;
    try {
      if (overlay.isLibrarySort && !overlay.isLibrarySort(target)) return false;
      var entry = mounted[mounted.length-1], next;
      if (entry) {
        next = overlay.librarySort(entry.id,target);
        if (!next) return false;
        entry.update(next);
        entry.id = target;
      } else {
        var slots = [];
        for (var i=0;i<pieces.length;i++) {
          var part = pieces[i];
          if (slots[part.index]) { sortMisses = bump(sortMisses); return sortScreen(target); }
          slots[part.index] = part;
        }
        next = slots[0] && overlay.librarySort(slots[0].id,target);
        if (!next || !next.children.every(function (_,n) { return !!slots[n]; })) {
          return sortScreen(target);
        }
        slots.forEach(function (piece) { piece.update(next); piece.id = target; });
        splitSorts = bump(splitSorts);
      }
      liveSorts = bump(liveSorts);
      return true;
    } catch (_) { errors = bump(errors); return false; }
  }

  // Focus and artwork can be on different elements. Inspect only data
  // properties on a bounded child tree and ignore multi-thumbnail parents.
  function slideIdentity(node) {
    if (!node || typeof node !== 'object') return null;
    var fields = ['zoneId','componentId','id','focusKey','name','emsZoneId','emsComponentId'];
    var known = null;
    for (var i=0;i<fields.length;i++) {
      var id = valueOf(node,fields[i]);
      if (typeof id !== 'string' || id.length < 36 || id.length > 140) continue;
      if (!known) known = activeSlides();
      if (!known) return null;
      for (var j=0;j<known.length;j++) {
        var slide = known[j];
        if (slide.zone && (id === slide.zone || id === slide.component ||
            id.indexOf(slide.zone) !== -1 || (slide.component && id.indexOf(slide.component) !== -1)))
          return slide.thumb;
      }
    }
    return null;
  }
  function relatedThumb(props, child) {
    var result = '', ambiguous = false, budget = 24;
    function visit(node, depth) {
      if (!node || typeof node !== 'object' || depth > 4 || --budget < 0 || ambiguous) return;
      if (Array.isArray(node)) {
        if (node.length > 5) { ambiguous = true; return; }
        for (var j=0;j<node.length;j++) visit(node[j],depth+1);
        return;
      }
      var field = sourceField(node);
      var match = field && field.url.indexOf('&slide=') !== -1 ? field.url : slideIdentity(node);
      if (match) {
        if (result && result !== match) ambiguous = true;
        result = match;
        return;
      }
      var keys = ['props','attributes','component','componentData','emsComponent','telemetryData','model','item','data','children'];
      for (var k=0;k<keys.length;k++) {
        var next = valueOf(node,keys[k]);
        if (next) visit(next,depth+1);
      }
    }
    visit(props,0);
    visit(child,0);
    if (ambiguous || budget < 0) return null;
    return result || null;
  }

  // Observe only the parent chain of a validated local thumbnail or grid tile.
  // No React nodes are retained, and only fixed field names leave the renderer.
  var parentPaths = {carousel:'',library:''}, parentReads = 0, noParent = 0;
  var jsxCalls = 0, cloneBinds = 0, parentSignals = 0, localPress = 0;
  var extraHooks = [];
  function focusedSlide(props) {
    var id = valueOf(props,'focusedZoneId') || valueOf(props,'focusedComponentId');
    if (typeof id === 'string') return slideIdentity({id:id});
    var child = valueOf(props,'focusedChild');
    return child && slideIdentity(child);
  }
  function traceParents(element,kind,thumb,react) {
    if (!root.__kfcStoreDiagnosticsV1 && !thumb) return;
    if (!thumb && parentPaths.library) return;
    var owner = valueOf(element,'_owner');
    if (!owner) {
      // Production builds may omit element._owner. Read only the current
      // render, if React exposes it. Never traverse siblings or state.
      var shared = valueOf(react,'__SECRET_INTERNALS_DO_NOT_USE_OR_YOU_WILL_BE_FIRED');
      owner = valueOf(valueOf(shared,'ReactCurrentOwner'),'current');
    }
    if (!owner) { noParent = bump(noParent); return; }
    var path = [], focused = false;
    parentReads = bump(parentReads);
    for (var depth=0;owner && depth<16;depth++,owner=valueOf(owner,'return')) {
      var props = valueOf(owner,'pendingProps') || valueOf(owner,'memoizedProps');
      if (!props) continue;
      var keys = shape(props);
      if (keys) path.push(depth+'='+keys);
      // A row's focus alone does not identify an individual thumbnail.
      if (thumb && focusedSlide(props) === thumb) focused = true;
      if (thumb && (valueOf(props,'focused') === true || valueOf(props,'isFocused') === true ||
          valueOf(props,'hasFocus') === true || valueOf(props,'isHighlighted') === true) &&
          relatedThumb(props,null) === thumb) focused = true;
    }
    var summary = path.join(';').slice(0,440);
    if (summary.length > parentPaths[kind].length) parentPaths[kind] = summary;
    if (focused) { parentSignals = bump(parentSignals); queueSlide(thumb); }
  }
  var focusEpoch = 0;
  function queueSlide(thumb) {
    var epoch = ++focusEpoch;
    root.setTimeout(function () {
      if (epoch === focusEpoch && renderReady()) selectSlide(thumb);
    },0);
  }
  function hasFocusHandler(props) {
    return typeof valueOf(props,'onFocus') === 'function' ||
      typeof valueOf(props,'onFocusChange') === 'function' ||
      typeof valueOf(props,'onFocusIn') === 'function' ||
      typeof valueOf(props,'onFocusChanged') === 'function' ||
      typeof valueOf(props,'onHighlight') === 'function';
  }
  // Controls can be flattened into a native pressable and text children.
  // Read only bounded data fields, never React internals, getters or refs.
  var controlRoute = '', controls = null, controlBinds = 0, controlPresses = 0;
  function controlMap(overlay) {
    var screen = root.__kfcStoreSearchBackAdapterV1, catalog = root.__kfcStoreCatalogAdapterV1;
    var route = mounted.length && mounted[mounted.length-1].id ||
      screen && screen.libraryRoute && screen.libraryRoute() ||
      catalog && catalog.libraryRoute && catalog.libraryRoute();
    if (!route || !overlay || !overlay.libraryView) return null;
    if (route === controlRoute) return controls;
    var view = overlay.libraryView(route);
    if (!view) return null;
    var map = Object.create(null);
    view.children.slice(2).forEach(function (node) {
      var target = node.attributes.link.slice(9);
      map[node.zoneId] = map[node.id] = map[node.name] = target;
      map[node.attributes.text] = target;
      if (node.name.indexOf('KFC sort-') === 0) map[node.name.slice(9)] = target;
    });
    controlRoute = route;
    return controls = map;
  }
  var fields = ['link','interactLink','attributes','component','componentData','emsComponent',
    'telemetryData','model','data','node','item','action','actions','children','props','content','element'];
  var tokens = ['name','reportingName','componentId','zoneId','emsComponentId','emsZoneId','id',
    'focusKey','text','label','title','accessibilityLabel'];
  // Also sample recognizable labels that receive no press callback.
  // Their parent may be the actionable component on this firmware.
  var controlSamples = 0;
  function sampleControl(props,child) {
    if (controlSamples >= 4 || !root.__kfcStoreDiagnosticsV1) return;
    var name = valueOf(props,'name'), text = valueOf(props,'text') ||
      valueOf(props,'label') || valueOf(props,'children') || child;
    var named = typeof name === 'string' && /^KFC (sort-(Title|Size|Platform|Type)|mode)$/.test(name);
    if (!named && (typeof text !== 'string' ||
        !/^(?:(?:Title|Size|Platform|Type)(?: [\u2191\u2193])?|Show (?:games|packages))$/.test(text))) return;
    if (!named && !controlMap(root.KfcFullOverlay)) return;
    ++controlSamples;
    traceSort(named ? 'control' : 'label',props);
  }
  function bindSortPress(props,child) {
    var handler = typeof valueOf(props,'onPress') === 'function' ? 'onPress' : 'onSelect';
    var prior = valueOf(props,handler), overlay = root.KfcFullOverlay;
    if (typeof prior !== 'function' || !overlay || !overlay.isLibrarySort ||
        own(props,'isLoadingTileData') || own(props,'productId') || own(props,'media')) return props;
    var map = controlMap(overlay), target = '', via = '', budget = 24, reject = false;
    function match(id,how) {
      if (typeof id !== 'string' || !overlay.isLibrarySort(id)) return;
      if (target && target !== id) reject = true;
      if (!target || how === 'link' || how === 'action') via = how;
      target = id;
    }
    function visit(node,depth) {
      if (!node || reject || depth > 6) return;
      if (typeof node === 'string') {
        if (node.slice(0,9) === 'EMS_VIEW:') match(node.slice(9),'link');
        else if (map) match(map[node],'text');
        return;
      }
      if (typeof node !== 'object' || --budget < 0) return;
      if (Array.isArray(node)) {
        if (node.length > 5) { reject = true; return; }
        for (var n=0;n<node.length;n++) visit(valueOf(node,n),depth+1);
        return;
      }
      var name = valueOf(node,'name');
      if (own(node,'productId') || (typeof name === 'string' && /^KF0000-/.test(name))) { reject = true; return; }
      var kind = valueOf(node,'type');
      if (kind === 'NAVIGATE') {
        if (valueOf(node,'targetType') !== 'EMS_VIEW') reject = true;
        else match(valueOf(node,'target'),'action');
      } else if (kind === 'EMS_VIEW') match(valueOf(node,'id'),'link');
      if (map) for (var t=0;t<tokens.length;t++) {
        var token = valueOf(node,tokens[t]);
        if (typeof token === 'string') match(map[token],tokens[t]);
      }
      for (var i=0;i<fields.length;i++) {
        var item = valueOf(node,fields[i]);
        if (item) visit(item,depth+1);
      }
    }
    visit(props,0);
    if (child) visit(child,1);
    if (reject || !target) {
      if (map && !reject && !target && !unmatched) { unmatched = true; traceSort('unmatched',props); }
      return props;
    }
    controlBinds = bump(controlBinds);
    if (controlBinds < 8) traceSort('bind-'+via,props);
    var copy = Object.assign({},props);
    copy[handler] = function () {
      controlPresses = bump(controlPresses);
      traceSort('press-'+handler,props);
      if (sortLibrary(target)) { localPress = bump(localPress); return; }
      return Reflect.apply(prior,this,arguments);
    };
    return copy;
  }
  var unmatched = false;

  // Reuse the Store text nodes so selection and queue status can change
  // without replacing a screen, its focused pressable or the artwork.
  function pickerControl(model,props,child) {
    if (typeof valueOf(props,'onPress') !== 'function') return null;
    var keys = ['name','zoneId','componentId','id','accessibilityLabel','title'];
    for (var i=0;i<keys.length;i++) {
      var value = valueOf(props,keys[i]);
      if (typeof value === 'string' && model.names[value]) return model.names[value];
    }
    for (var n=0;n<4 && child;n++) {
      if (typeof child === 'string') return model.names[child];
      child = valueOf(valueOf(child,'props'),'children');
    }
    return null;
  }
  function pickerArtField(model,props) {
    var keys = ['imageUrl','uri','source','media','src'];
    for (var i=0;i<keys.length;i++) {
      var source = valueOf(props,keys[i]);
      if (!source) continue;
      var url = typeof source === 'string' ? source : valueOf(source,'uri');
      var role = typeof url==='string' && model.surfaces && model.surfaces[url];
      if (role || (model.originalCover && url===model.originalCover))
        return {name:keys[i],nested:source!==url,role:role || 'cover'};
    }
    return null;
  }
  function packageLabel(react) {
    return function PickerText(input) {
      var model = input.model, args = input.args.slice();
      var pair = react.useState(0);
      react.useEffect(function () { return model.subscribe(pair[1],input.role); },[model,input.role]);
      var props = args[1] = Object.assign({},args[1]);
      if (input.art) {
        var field = input.art;
        var artState = field.role==='cover' ? null : model.state(field.role);
        var url = artState ? artState.url : model.cover();
        if (field.role==='meter' && !artState.hidden) {
          traceSort('picker-meter');
          var previousLoad = props.onLoad;
          props.onLoad = function () {
            model.meterLoaded(artState.meter);
            if (typeof previousLoad==='function') return Reflect.apply(previousLoad,this,arguments);
          };
        }
        if (field.role.slice(0,5)==='panel') traceSort('picker-panel');
        if (field.nested) props[field.name] = Object.assign({},props[field.name],{uri:url});
        else props[field.name] = url;
        if (field.role==='meter' || field.role==='meterBack') {
          // Preserve the native image and its original key across progress ticks.
          props.fadeDuration = 0;
        } else if (input.jsx) args[2] = url;
        else props.key = url;
        return Reflect.apply(input.factory,react,args);
      }
      var state = model.state(input.role);
      if (input.control) {
        if (state.hidden) return null;
        if (typeof props.accessibilityLabel === 'string') props.accessibilityLabel = state.accessibility || state.text;
        if (typeof props.title === 'string') props.title = state.text;
      }
      if (input.label) {
        if (input.positional) args[2] = state.text;
        else props.children = state.text;
      }
      if (input.label) {
        var style = {};
        if (input.role.slice(0,6)==='cursor') {
          style = {fontSize:1};
        } else if (input.role.slice(0,4)==='size') {
          style = {textAlign:'right',color:'#d3def2'};
        } else if (input.role==='caption' || input.role==='range') {
          style = {color:'#bdcee0'};
        }
        if (state.disabled) { style.opacity=0.48; style.color='#b3bfce'; }
        if (Object.keys(style).length)
          props.style = Array.isArray(props.style) ? props.style.concat([style]) :
            props.style && typeof props.style !== 'object' ? [props.style,style] :
            Object.assign({},props.style,style);
      }
      return Reflect.apply(input.factory,react,args);
    };
  }
  function pickerPress(model,role,props) {
    traceSort('picker-control',props);
    var copy = Object.assign({},props);
    copy.onPress = function () { model.press(role); };
    var prior = valueOf(props,'onFocus');
    copy.onFocus = function (event) {
      var detail = valueOf(event,'nativeEvent') || event;
      if (event!==false && valueOf(detail,'focused')!==false && valueOf(detail,'isFocused')!==false)
        model.focus(role);
      if (typeof prior==='function') return Reflect.apply(prior,this,arguments);
    };
    return copy;
  }
  // React's automatic JSX runtime and cloneElement may create focus owners
  // without ever calling the exported createElement. Preserve JSX's third
  // argument as a key and keep existing children, refs and event handlers.
  function makeFactory(react,create,original,jsx,Artwork,Library) {
    var PickerText = packageLabel(react);
    return function (type, props) {
      if (jsx) jsxCalls = bump(jsxCalls);
      var recovered = jsx ? props : recoverLoadedTile(type,props), args = arguments;
      var thumb = null, traceGrid = !jsx && recovered !== props && !parentPaths.library;
      if (renderReady() && props && type !== Artwork && type !== Library) try {
        var full = root.KfcFullOverlay;
        var picker = full && full.livePicker && full.livePicker();
        if (picker && recovered === props && type !== PickerText) {
          var positional = !jsx && args.length === 3;
          var content = positional ? args[2] : valueOf(props,'children');
          var action = pickerControl(picker,props,content);
          if (action) {
            args = Array.prototype.slice.call(arguments);
            args[1] = pickerPress(picker,action,props);
          }
          var label = typeof content === 'string' && picker.labels[content];
          var art = !action && !label && pickerArtField(picker,props);
          if ((label || art || action) && react.useState && react.useEffect) {
            if (label || art) traceSort(art ? 'picker-art' : 'picker-label',props);
            return create.call(react,PickerText,{model:picker,role:action || label || (art && art.role),positional:positional,
              art:art,jsx:jsx,control:!!action,label:!!label,
              key:jsx ? args[2] : valueOf(props,'key'),factory:original,args:Array.prototype.slice.call(args)});
          }
          if (action) return Reflect.apply(original,this,args);
        }
        if (!picker && full && full.pickerRoute && typeof valueOf(props,'onPress') === 'function') {
          var productId = valueOf(props,'name'), host = root.__kfcStoreSearchBackAdapterV1;
          if (typeof productId === 'string' && /^KF0000-KFCB00000_00-[0-9A-F]{16}$/.test(productId) &&
              host && host.openFromAll && host.libraryRoute() && full.pickerRoute(full.detailViewId(productId))) {
            var pressTile = valueOf(recovered,'onPress');
            recovered = Object.assign({},recovered,{onPress:function () {
              if (host.openFromAll(full.detailViewId(productId))) return;
              return Reflect.apply(pressTile,this,arguments);
            }});
          }
        }
        if (listeners.length && recovered === props) {
          var selected = focusedSlide(props);
          if (selected && selected !== selectedThumb) { parentSignals = bump(parentSignals); queueSlide(selected); }
        }
        var binding = Library && recovered === props && typeof type !== 'string' && libraryProp(props);
        if (binding) {
          var key = jsx ? args[2] : valueOf(props,'key');
          return create.call(react,Library,{
            key:(key == null ? '' : key)+'@'+binding.zone, binding:binding,
            args:Array.prototype.slice.call(args),factory:original,jsx:jsx
          });
        }
        var field = sourceField(props);
        thumb = field && field.url.indexOf('&slide=') !== -1 ? field.url : null;
        var focused = valueOf(props,'isFocused') === true || valueOf(props,'focused') === true ||
          valueOf(props,'hasFocus') === true || valueOf(props,'isHighlighted') === true;
        if (!thumb && !field && (focused || hasFocusHandler(props)) && recovered === props) {
          focusOwners = bump(focusOwners);
          if (listeners.length && !focusShape && root.__kfcStoreDiagnosticsV1) focusShape = shape(props);
          thumb = relatedThumb(props, !jsx && args.length === 3 ? args[2] : null);
          if (thumb) parentBinds = bump(parentBinds);
        }
        if (thumb) {
          thumbBinds = bump(thumbBinds);
          if (!thumbShape && root.__kfcStoreDiagnosticsV1) thumbShape = shape(props);
          recovered = bindSlide(recovered,thumb);
          if (focused) { focusedProps = bump(focusedProps); queueSlide(thumb); }
        } else if (recovered === props) {
          var child = !jsx && args.length === 3 ? args[2] : null;
          if (!field && controlSamples < 4) sampleControl(props,child);
          recovered = bindSortPress(props,child);
        }
        // Leave revision 24's image and recycled-tile path on createElement.
        if (!jsx && Artwork && field && (field.url.endsWith('&original=stage') || field.url.endsWith('&original=square'))) {
          var stage = field.url.endsWith('&original=stage');
          if (!stage || activeSlides()) return create.call(react,Artwork,{
            key: valueOf(props,'key') || field.url, args:Array.prototype.slice.call(args), field:field, stage:stage
          });
        }
      } catch (_) { errors = bump(errors); }
      if (recovered !== props) { args = Array.prototype.slice.call(arguments); args[1] = recovered; }
      var result = Reflect.apply(original,this,args);
      if (thumb || traceGrid) try { traceParents(result,thumb ? 'carousel' : 'library',thumb,react); }
      catch (_) { errors = bump(errors); }
      return result;
    };
  }
  function addFactory(object,key,wrapper) {
    var desc = Object.getOwnPropertyDescriptor(object,key);
    if (!desc || !desc.writable || typeof desc.value !== 'function') return;
    object[key] = wrapper;
    if (object[key] === wrapper) extraHooks.push({object:object,key:key,original:desc.value,wrapper:wrapper});
  }
  function observeReact(exports) {
    var original = valueOf(exports,'createElement'), clone = valueOf(exports,'cloneElement');
    if (typeof original !== 'function' || typeof clone !== 'function' ||
        typeof valueOf(exports,'isValidElement') !== 'function' ||
        !Object.getOwnPropertyDescriptor(exports,'createElement').writable ||
        renderHooks.some(function (hook) { return hook.exports === exports; })) return;
    var Artwork = makeArtworkView(exports,original), Library = makeLibraryView(exports,original);
    var wrapper = makeFactory(exports,original,original,false,Artwork,Library);
    exports.createElement = wrapper;
    if (exports.createElement !== wrapper) return;
    renderHooks.push({exports:exports,original:original,wrapper:wrapper,Artwork:Artwork,Library:Library});
    addFactory(exports,'cloneElement',function (element,props) {
      var args = arguments;
      if (renderReady() && props && hasFocusHandler(props)) try {
        var thumb = relatedThumb(valueOf(element,'props'),props);
        if (thumb) {
          args = Array.prototype.slice.call(arguments);
          args[1] = bindSlide(props,thumb);
          cloneBinds = bump(cloneBinds);
        }
      } catch (_) { errors = bump(errors); }
      if (renderReady() && args === arguments && props && typeof valueOf(props,'onPress') === 'function') try {
        var full = root.KfcFullOverlay;
        var picker = full && full.livePicker && full.livePicker();
        var old = valueOf(element,'props');
        var role = picker && pickerControl(picker,Object.assign({},old,props),valueOf(old,'children'));
        var bound = role ? pickerPress(picker,role,Object.assign({onFocus:valueOf(old,'onFocus')},props)) :
          bindSortPress(props,old);
        if (bound !== props) { args = Array.prototype.slice.call(arguments); args[1] = bound; }
      } catch (_) { errors = bump(errors); }
      return Reflect.apply(clone,this,args);
    });
  }
  function observeJsx(runtime) {
    if (!runtime || typeof valueOf(runtime,'jsx') !== 'function' ||
        typeof valueOf(runtime,'jsxs') !== 'function' || !valueOf(runtime,'Fragment')) return;
    var react = renderHooks.filter(function (h) {
      return valueOf(h.exports,'Fragment') === valueOf(runtime,'Fragment');
    });
    if (react.length !== 1) return;
    var h = react[0];
    ['jsx','jsxs'].forEach(function (key) {
      if (extraHooks.some(function (x) {return x.object === runtime && x.key === key;})) return;
      addFactory(runtime,key,makeFactory(h.exports,h.original,valueOf(runtime,key),true,h.Artwork,h.Library));
    });
  }
  function scanRendering() {
    if (!renderRequire || state === 7) return;
    try {
      var runtimes = [];
      Object.keys(renderRequire.c).slice(0, 1774).forEach(function (id) {
        try {
          var exports = valueOf(renderRequire.c[id], 'exports');
          observeReact(exports);
          observeReact(valueOf(exports, 'default'));
          if (valueOf(exports,'jsx')) runtimes.push(exports);
          if (valueOf(valueOf(exports,'default'),'jsx')) runtimes.push(valueOf(exports,'default'));
        } catch (_) {}
      });
      runtimes.forEach(observeJsx);
    } catch (_) {}
  }

  function bump(number) { return number < 65535 ? number + 1 : 65535; }
  function own(object, key) {
    return Reflect.apply(Object.prototype.hasOwnProperty, object, [key]);
  }
  function matchesRoute(value, route) {
    if (typeof value !== 'string' || !configuredOrigin ||
        value.slice(0, configuredOrigin.length) !== configuredOrigin ||
        value.charAt(configuredOrigin.length) !== '/') return false;
    return route.test(value.slice(configuredOrigin.length));
  }
  function stopTimer() {
    if (timer !== null) {
      root.clearTimeout(timer);
      timer = null;
    }
  }
  function restoreFactory() {
    if (moduleTable && factoryShim && moduleTable[529] === factoryShim) {
      try { moduleTable[529] = originalFactory; }
      catch (_) { errors = bump(errors); }
    }
  }
  function restoreExports() {
    if (!exportObject) return;
    if (wrappedNetwork && exportObject.getNetworkImageURL === wrappedNetwork) {
      try { exportObject.getNetworkImageURL = originalNetwork; }
      catch (_) { errors = bump(errors); }
    }
    if (wrappedBoxArt && exportObject.getBoxArtUrl === wrappedBoxArt) {
      try { exportObject.getBoxArtUrl = originalBoxArt; }
      catch (_) { errors = bump(errors); }
    }
  }
  function allowedArt(value) {
    if (renderReady() && matchesRoute(value,/^\/api\/art\/picker\/(?:meter-(?:off|hold|100|[1-9]?[0-9])|row-[0-7]-(?:normal|selected|focus|muted|empty))\.png$/) &&
        root.__kfcStoreFetchAdapterV1 && root.__kfcStoreFetchAdapterV1.status().installed) return true;
    if (renderReady() && matchesRoute(value,/^\/api\/art\/platform\/(ps5|ps4|both)\.png$/) &&
        root.__kfcStoreFetchAdapterV1 && root.__kfcStoreFetchAdapterV1.status().installed) return true;
    if (renderReady() && localVariant(value)) value = value.split('?')[0];
    if (!renderReady() || typeof value !== 'string' || !allowed ||
        !(matchesRoute(value, pkgmgrArt) || matchesRoute(value, packageArt) || matchesRoute(value, metadataArt) ||
          matchesRoute(value, enrichedArt) || matchesRoute(value, campaignArt) ||
          matchesRoute(value, campaignArtV2)) ||
        !own(allowed, value)) return false;
    var adapter = root.__kfcStoreFetchAdapterV1;
    try { return !!(adapter && adapter.status().installed); }
    catch (_) { errors = bump(errors); return false; }
  }
  function projectedArt(product) {
    var adapter = root.__kfcStoreFetchAdapterV1;
    if (!product || typeof product.id !== 'string' ||
        !adapter || !adapter.status().installed ||
        !adapter.isSyntheticProductId(product.id)) return null;
    var images = product.media && product.media.images;
    if (!Array.isArray(images) || images.length > 8) return null;
    for (var i = 0; i < images.length; ++i) {
      var url = images[i] && images[i].url;
      if (allowedArt(url)) return url;
    }
    return null;
  }
  function decorate(exports) {
    var networkDescriptor = exports &&
      Object.getOwnPropertyDescriptor(exports, 'getNetworkImageURL');
    var boxDescriptor = exports &&
      Object.getOwnPropertyDescriptor(exports, 'getBoxArtUrl');
    if (!networkDescriptor || !networkDescriptor.writable ||
        typeof networkDescriptor.value !== 'function' ||
        !boxDescriptor || !boxDescriptor.writable ||
        typeof boxDescriptor.value !== 'function') {
      state = 6;
      return false;
    }
    var priorNetwork = networkDescriptor.value;
    var priorBoxArt = boxDescriptor.value;
    var nextNetwork = function (url) {
      if (allowedArt(url)) {
        networkBypass = bump(networkBypass);
        return url;
      }
      delegatedCalls = bump(delegatedCalls);
      return Reflect.apply(priorNetwork, this, arguments);
    };
    var nextBoxArt = function (sku) {
      var url = null;
      try { url = projectedArt(sku && sku.product); }
      catch (_) { errors = bump(errors); }
      if (url) {
        boxArtBypass = bump(boxArtBypass);
        return url;
      }
      delegatedCalls = bump(delegatedCalls);
      return Reflect.apply(priorBoxArt, this, arguments);
    };
    try {
      exports.getNetworkImageURL = nextNetwork;
      if (exports.getNetworkImageURL !== nextNetwork) throw new Error('readonly');
      exports.getBoxArtUrl = nextBoxArt;
      if (exports.getBoxArtUrl !== nextBoxArt) throw new Error('readonly');
      exportObject = exports;
      originalNetwork = priorNetwork;
      originalBoxArt = priorBoxArt;
      wrappedNetwork = nextNetwork;
      wrappedBoxArt = nextBoxArt;
      state = 3;
      return true;
    } catch (_) {
      errors = bump(errors);
      try {
        if (exports.getNetworkImageURL === nextNetwork)
          exports.getNetworkImageURL = priorNetwork;
        if (exports.getBoxArtUrl === nextBoxArt)
          exports.getBoxArtUrl = priorBoxArt;
      } catch (_) { errors = bump(errors); }
      state = 6;
      return false;
    }
  }

  function collectArtwork(adapter, categoryId) {
    var page;
    try { page = adapter.syntheticCategoryPage(categoryId, 0, 1000); }
    catch (_) { return null; }
    if (!page || !Array.isArray(page.products) ||
        page.products.length < 1 || page.products.length > 1000) return null;
    var urls = Object.create(null);
    var count = 0;
    for (var i = 0; i < page.products.length; ++i) {
      var product = page.products[i];
      if (!product || !adapter.isSyntheticProductId(product.id)) return null;
      var images = product.media && product.media.images;
      if (!Array.isArray(images) || images.length > 8) return null;
      for (var j = 0; j < images.length; ++j) {
        var url = images[j] && images[j].url;
        if ((matchesRoute(url, pkgmgrArt) || matchesRoute(url, packageArt) || matchesRoute(url, metadataArt) ||
             matchesRoute(url, enrichedArt) || matchesRoute(url, campaignArt)) &&
            !own(urls, url)) {
          urls[url] = true;
          count++;
        }
      }
      var campaign = product.campaignArtwork;
      if (campaign) {
        var bySize = campaign.bySize;
        if (campaign.version !== 2 || !bySize ||
            typeof bySize !== 'object' || Array.isArray(bySize) ||
            Object.keys(bySize).length !== campaignSizes.length) return null;
        for (j = 0; j < campaignSizes.length; ++j) {
          var size = campaignSizes[j];
          url = bySize[size];
          if (!matchesRoute(url, campaignArtV2) ||
              url.indexOf('-' + size + '-v2-') === -1) return null;
          if (!own(urls, url)) {
            urls[url] = true;
            count++;
          }
        }
      }
    }
    return count ? {urls: urls, count: count} : null;
  }

  function armWithMode(options, mode) {
    var adapter = root.__kfcStoreFetchAdapterV1;
    var bgs = root.__kfcStoreBgsAdapterV1;
    if (state !== 0 || !options ||
        (mode === 1 && options.verifiedHbcSha256 !== otaSha256) ||
        (mode !== 1 && mode !== 2) ||
        typeof options.categoryId !== 'string' ||
        typeof options.origin !== 'string' ||
        options.origin.length < 8 || options.origin.length > 255 ||
        !adapter || typeof adapter.isSyntheticProductId !== 'function' ||
        typeof adapter.syntheticCategoryPage !== 'function' ||
        !adapter.status().installed ||
        !bgs || typeof bgs.armVisualOnly !== 'function' ||
        !root.Reflect || typeof root.Reflect.apply !== 'function' ||
        typeof root.setTimeout !== 'function' ||
        typeof root.clearTimeout !== 'function') return false;
    configuredOrigin = options.origin;
    var artwork = collectArtwork(adapter, options.categoryId);
    if (!artwork) {
      configuredOrigin = null;
      return false;
    }
    allowed = artwork.urls;
    allowedCount = artwork.count;
    gateMode = mode;
    state = 1;
    try {
      timer = root.setTimeout(function () {
        // The deadline is for loader discovery only. A queued callback
        // must not undo an already captured lazy module.
        if (state === 1) state = 5;
        timer = null;
      }, maxArmMs);
      return true;
    } catch (_) {
      errors = bump(errors);
      allowed = null;
      allowedCount = 0;
      configuredOrigin = null;
      state = 6;
      return false;
    }
  }
  function arm(options) { return armWithMode(options, 1); }
  function armVisualOnly(options) { return armWithMode(options, 2); }

  // Called only by bgs-adapter.js after its strict #606 entry capture.
  function captureLoader(req, mode) {
    if (state !== 1 || gateMode !== mode || !req ||
        typeof req !== 'function' || req.s !== 606 ||
        !Array.isArray(req.m) || req.m.length !== 1774 ||
        typeof req.m[606] !== 'function' ||
        typeof req.m[529] !== 'function' ||
        typeof req.m[1105] !== 'function' ||
        typeof req.m[1107] !== 'function' || !req.c ||
        !req.c[606] || req.c[606].i !== 606) return false;
    stopTimer();
    captures = bump(captures);
    renderRequire = req;
    var diagnostics = root.__kfcStoreDiagnosticsV1;
    if (diagnostics && typeof diagnostics.trackLibrary === 'function') diagnostics.trackLibrary();
    scanRendering();
    [0, 1000, 5000].forEach(function (ms) { root.setTimeout(scanRendering, ms); });
    if (own(req.c, 529)) {
      var cached = req.c[529];
      if (!cached || cached.i !== 529 || !cached.exports) {
        state = 6;
        return false;
      }
      stopTimer();
      return decorate(cached.exports);
    }
    moduleTable = req.m;
    originalFactory = moduleTable[529];
    factoryShim = function (module, exports, innerRequire) {
      restoreFactory();
      stopTimer();
      var result;
      try {
        result = Reflect.apply(originalFactory, this,
                               [module, exports, innerRequire]);
      } catch (error) {
        state = 8;
        throw error;
      }
      if (state === 2) decorate(module && module.exports);
      return result;
    };
    try {
      moduleTable[529] = factoryShim;
      state = moduleTable[529] === factoryShim ? 2 : 6;
      return state === 2;
    } catch (_) {
      errors = bump(errors);
      state = 6;
      return false;
    }
  }
  function captureVerifiedLoader(req, digest) {
    return digest === otaSha256 && captureLoader(req, 1);
  }
  function captureVisualLoader(req) { return captureLoader(req, 2); }
  function finishBundle() {
    scanRendering();
    if (state === 1) state = 4;
    if (state === 4) {
      restoreFactory();
      stopTimer();
    }
  }
  function uninstall() {
    renderHooks.forEach(function (hook) {
      try { if (hook.exports.createElement === hook.wrapper) hook.exports.createElement = hook.original; } catch (_) {}
    });
    extraHooks.forEach(function (hook) {
      try { if (hook.object[hook.key] === hook.wrapper) hook.object[hook.key] = hook.original; } catch (_) {}
    });
    extraHooks = []; pieces = []; focusEpoch++;
    renderHooks = [];
    listeners = []; selectedThumb = ''; mounted = [];
    renderRequire = null;
    restoreFactory();
    restoreExports();
    stopTimer();
    allowed = null;
    allowedCount = 0;
    configuredOrigin = null;
    state = 7;
  }
  function status() {
    return {state: state, gateMode: gateMode, captures: captures,
      allowedUrls: allowedCount, networkBypass: networkBypass,
      boxArtBypass: boxArtBypass, delegatedCalls: delegatedCalls,
      recoveredTiles: recoveredTiles, suppliedMedia: suppliedMedia,
      jsxHooks:extraHooks.filter(function(h){return h.key!=='cloneElement';}).length,
      jsxCalls:jsxCalls, cloneBinds:cloneBinds, parentReads:parentReads, noParent:noParent,
      parentSignals:parentSignals, carouselPath:parentPaths.carousel, libraryPath:parentPaths.library,
      controlBinds:controlBinds,controlPresses:controlPresses, pieces:pieces.length, splitSorts:splitSorts, sortMisses:sortMisses, localPress:localPress, commits:commits,
      renderReady:renderReady(), focusOwners:focusOwners, thumbCallbacks:thumbCallbacks, focusEvents:focusEvents,
      focusShape:focusShape, thumbShape:thumbShape,
      hooks:renderHooks.length, stages:stageRenders, listeners:listeners.length, thumbs:thumbBinds,
      parents:parentBinds, focusProps:focusedProps, views:viewProps, grids:gridProps, mounted:mounted.length,
      viewField:viewField, gridField:gridField, liveSorts:liveSorts, sortFallbacks:sortFallbacks, wrapperTiles:wrapperTiles,
      focusedSlides: focusedSlides, shelfRetries: shelfRetries,
      mediaLoaded: mediaLoaded, mediaFailed: mediaFailed, errors: errors};
  }
  root[slot] = {sortLibrary:sortLibrary, arm: arm, armVisualOnly: armVisualOnly,
                captureVerifiedLoader: captureVerifiedLoader,
                captureVisualLoader: captureVisualLoader,
                finishBundle: finishBundle, uninstall: uninstall,
                status: status};
})(typeof globalThis !== 'undefined' ? globalThis : this);
