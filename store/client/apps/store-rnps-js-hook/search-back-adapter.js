/* Opt-in Back handling for All, account and Search results in the original Store.
 * The stock StandaloneView exits the app on Circle. This adapter changes
 * only recognized routes with the
 * matching StandaloneView at the top.
 * Evaluation is inert; the ShellUI Store gate must arm and capture it. */
(function (root) {
  'use strict';
  var slot = '__kfcStoreSearchBackAdapterV1';
  if (!root || root[slot]) return;
  var resultLink = /^EMS_VIEW:4b464353-5253-8000-8006-[0-9a-f]{12}$/i;
  var accountLink = /^EMS_(?:VIEW|CATEGORY):([0-9a-f]{8}-[0-9a-f]{4}-8[0-9a-f]{3}-8[0-9a-f]00-)(4b46434c4f47|4b46434c5047|4b46434c4143|4b46434c4156|4b46434c5057|4b46434c5355|4b4643525047|4b4643525056|4b4643524143|4b4643524156|4b4643525057|4b4643524346|4b4643525355|4b46434f5056|4b46434f5047|4b46434f4143|4b46434f4156)$/i;
  var state = 0; // 0 idle, 1 armed, 2 captured, 3 decorated, 4 missed, 5 stopped
  var requireStore = null, table = null, priorFactory = null, factoryShim = null;
  var exportObject = null, priorComponent = null, wrappedComponent = null;
  var seen = 0, eligible = 0, handled = 0, delegated = 0, errors = 0;
  function bump(n) { return n < 65535 ? n + 1 : n; }
  function emitStatus() {
    try {
      if (root.console && typeof root.console.log === 'function')
        root.console.log('kfcsback1|' + state + '|' + eligible + '|' +
          handled + '|' + delegated + '|' + errors);
    } catch (_) {}
  }
  function own(object, key) {
    return Reflect.apply(Object.prototype.hasOwnProperty, object, [key]);
  }
  function stackMatches(navigation, link) {
    try {
      if (!navigation || typeof navigation.goBack !== 'function' ||
          typeof navigation.getParam !== 'function' ||
          navigation.getParam('link') !== link) return false;
      var exported = requireStore(86);
      var service = exported && exported.NavigationService;
      var ref = service && service.navigatorRef &&
        service.navigatorRef.current;
      var nav = ref && ref.state && ref.state.nav;
      var routes = nav && nav.routes;
      if (!Array.isArray(routes) || routes.length < 2 || routes.length > 4 ||
          nav.index !== routes.length - 1 ||
          !routes[0] || routes[0].routeName !== 'Main') return false;
      var top = routes[routes.length - 1];
      if (!top || top.routeName !== 'StandaloneView' ||
          !top.params || top.params.link !== link ||
          !navigation.state ||
          navigation.state.key !== top.key) return false;
      if (typeof service.getCurrentRoute === 'function' &&
          service.getCurrentRoute() !== top) return false;
      return true;
    } catch (_) { errors = bump(errors); return false; }
  }
  function accountBackCount(navigation, link) {
    try {
      if (root.__kfcStoreNativeLoginArmedV1 !== true ||
          !navigation || typeof navigation.getParam !== 'function' ||
          navigation.getParam('link') !== link) return 0;
      var match = accountLink.exec(link);
      if (!match) return 0;
      var prefix = match[1];
      var detail = prefix + '4b4643444554';
      var full = root.KfcFullOverlay;
      if (!full || typeof full.accountFormViewForDetail !== 'function' ||
          !full.accountFormViewForDetail(detail, 'sign_in')) return 0;
      var exported = requireStore(86);
      var service = exported && exported.NavigationService;
      var ref = service && service.navigatorRef && service.navigatorRef.current;
      var nav = ref && ref.state && ref.state.nav;
      var routes = nav && nav.routes;
      var activeIndex = nav && nav.index;
      if (!Array.isArray(routes) || routes.length < 2 || routes.length > 64 ||
          typeof activeIndex !== 'number' ||
          Math.floor(activeIndex) !== activeIndex || activeIndex < 1 ||
          activeIndex >= routes.length) return 0;
      var top = routes[activeIndex];
      if (!top || top.routeName !== 'StandaloneView' || !top.params ||
          top.params.link !== link || !navigation.state ||
          navigation.state.key !== top.key ||
          (typeof service.getCurrentRoute === 'function' &&
           service.getCurrentRoute() !== top)) return 0;
      var index = activeIndex - 1;
      while (index >= 0 && routes[index] &&
             routes[index].routeName === 'StandaloneView' &&
             routes[index].params &&
             accountLink.test(routes[index].params.link || '') &&
             accountLink.exec(routes[index].params.link)[1] === prefix) --index;
      if (index < 0 || !routes[index] ||
          routes[index].routeName !== 'StandaloneView' ||
          !routes[index].params)
        return 0;
      var originLink = routes[index].params.link;
      var utility = typeof full.utilityViewIds === 'function' &&
        typeof full.hasCommittedUtilityViews === 'function' &&
        full.hasCommittedUtilityViews() ? full.utilityViewIds() : null;
      if (originLink !== 'EMS_VIEW:' + detail &&
          (!utility || originLink !== 'EMS_VIEW:' + utility.wishlist))
        return 0;
      return activeIndex - index;
    } catch (_) { errors = bump(errors); return 0; }
  }
  // A local sort must never turn a detail screen or a Search result into
  // All. Match both the library route and the actual active stack key.
  var hosts = [], allMounts = 0, localSorts = 0, replacements = 0, allBacks = 0;
  function trace(stage) {
    var diag = root.__kfcStoreDiagnosticsV1;
    if (diag && diag.sort) diag.sort(stage);
  }
  function libraryId(link) {
    var full = root.KfcFullOverlay;
    var id = typeof link === 'string' && link.slice(0,9) === 'EMS_VIEW:' ?
      link.slice(9) : link && link.type === 'EMS_VIEW' && link.id;
    return id && full && full.isLibraryRoute && full.isLibraryRoute(id) ? id : '';
  }
  function routeId(route) {
    return route && route.routeName === 'StandaloneView' && route.params &&
      libraryId(route.params.link);
  }
  function activeAll() {
    if (!requireStore || state === 5) return null;
    var service = requireStore(86).NavigationService;
    var ref = service && service.navigatorRef && service.navigatorRef.current;
    var nav = ref && ref.state && ref.state.nav;
    if (!nav || !Array.isArray(nav.routes) || nav.index !== nav.routes.length-1) return null;
    var top = nav.routes[nav.index], id = routeId(top);
    if (!id || !top.key) return null;
    var i = nav.index;
    while (i >= 0 && routeId(nav.routes[i])) --i;
    return {ref:ref,top:top,id:id,count:i < 0 ? 0 : nav.index-i};
  }
  function libraryRoute() {
    return hosts.length ? hosts[hosts.length-1].id : '';
  }
  function sortLibrary(target) {
    try {
      var full = root.KfcFullOverlay, active = activeAll();
      if (!active || !full || !full.librarySort) { trace('no-stack'); return false; }
      for (var i=hosts.length-1;i>=0;--i) {
        var host = hosts[i];
        if (active.top.key !== host.key || active.id !== host.entry || host.detail) continue;
        if (!full.librarySort(host.id,target)) return false;
        host.update(target);
        host.id = target;
        localSorts = bump(localSorts);
        trace('local');
        return true;
      }
      // Older component shapes can still use a single history entry.
      if (!full.librarySort(active.id,target) || typeof active.ref.dispatch !== 'function') return false;
      var params = Object.assign({},active.top.params,{link:'EMS_VIEW:'+target,isInternalDeeplink:true});
      if (active.ref.dispatch({type:'Navigation/REPLACE',key:active.top.key,
          routeName:'StandaloneView',params:params,immediate:true}) === false) return false;
      replacements = bump(replacements);
      trace('replace');
      return true;
    } catch (_) { errors = bump(errors); trace('failed'); return false; }
  }
  function allBackCount(navigation, link) {
    if (!libraryId(link) || !navigation || !navigation.state) return 0;
    var active = activeAll();
    return active && active.top.key === navigation.state.key ? active.count : 0;
  }
  // All is already a standalone screen. Use its mounted content host
  // for details so leaving an installer cannot uncover a second All page.
  function openFromAll(id) {
    try {
      var full = root.KfcFullOverlay;
      if (!hosts.length || !full || !full.pickerRoute || !full.pickerRoute(id)) return false;
      var active = activeAll();
      if (!active) return false;
      for (var i=hosts.length-1;i>=0;--i) {
        var host = hosts[i];
        if (active.top.key !== host.key || active.id !== host.entry) continue;
        if (host.detail) return host.detail === id;
        host.update(id);
        host.detail = id;
        trace('picker-from-all');
        return true;
      }
    } catch (_) { errors = bump(errors); }
    return false;
  }
  function decorate(exports) {
    var descriptor = exports && Object.getOwnPropertyDescriptor(exports,
      'default');
    if (!descriptor || !descriptor.writable ||
        typeof descriptor.value !== 'function') return false;
    var prior = descriptor.value;
    var renderScreen = function (props) {
      var element = Reflect.apply(prior, this, arguments);
      ++seen;
      try {
        var navigation = props && props.navigation;
        var link = navigation && typeof navigation.getParam === 'function' ?
          navigation.getParam('link') : '';
        var accountCount = accountBackCount(navigation, link);
        if ((!resultLink.test(link) && !accountCount && !libraryId(link)) ||
            !element || !element.props ||
            typeof element.props.onBackKeyDown !== 'function') return element;
        var reactExport = requireStore(2);
        var react = reactExport && (reactExport.default || reactExport);
        if (!react || typeof react.cloneElement !== 'function') return element;
        var stockBack = element.props.onBackKeyDown;
        eligible = bump(eligible);
        if (eligible === 1 || eligible % 16 === 0) emitStatus();
        var used = false;
        return react.cloneElement(element, {onBackKeyDown: function () {
          if (used) return true;
          var accountPages = accountBackCount(navigation, link);
          var allPages = 0;
          try { allPages = allBackCount(navigation,link); } catch (_) { errors = bump(errors); }
          if (allPages || accountPages || (resultLink.test(link) && stackMatches(navigation, link))) {
            try {
              used = true;
              if (accountPages > 1 || allPages > 1) {
                var actionExport = requireStore(486);
                var actions = actionExport && actionExport.NavigationActions;
                var exported = requireStore(86);
                var service = exported && exported.NavigationService;
                var ref = service && service.navigatorRef &&
                  service.navigatorRef.current;
                if (!actions || typeof actions.pop !== 'function' ||
                    !ref || typeof ref.dispatch !== 'function')
                  throw new Error('account-pop-unavailable');
                if (ref.dispatch(actions.pop({n: accountPages || allPages,
                    immediate: true})) === false)
                  throw new Error('account-pop-rejected');
              } else if (navigation.goBack() === false) throw new Error('back-rejected');
              if (allPages) { allBacks = bump(allBacks); trace('back'); }
              if (accountPages) {
                var observer = root.__kfcStoreLoginActionObserverV1;
                if (observer && typeof observer.cancelFormFromBack ===
                    'function') observer.cancelFormFromBack(link);
              }
              handled = bump(handled);
              emitStatus();
              return true;
            } catch (_) { used = false; errors = bump(errors); }
          }
          delegated = bump(delegated);
          emitStatus();
          return Reflect.apply(stockBack, this, arguments);
        }});
      } catch (_) { errors = bump(errors); return element; }
    };
    // Keep hook ordering independent of other StandaloneView uses. Only
    // the inner content is re-keyed for mount-time EMS reads. The navigator
    // and its route params remain untouched.
    function AllHost(input) {
      var react = input.react, props = input.screen, nav = props.navigation;
      var pair = react.useState(input.entry), id = pair[0];
      react.useEffect(function () {
        var host = {entry:input.entry,key:nav.state.key,id:id,update:pair[1]};
        hosts.push(host);
        allMounts = bump(allMounts);
        trace('mount');
        return function () {
          var i = hosts.indexOf(host);
          if (i >= 0) hosts.splice(i,1);
        };
      },[input.entry,nav.state.key]);
      var link = typeof input.link === 'string' ? 'EMS_VIEW:'+id :
        Object.assign({},input.link,{id:id});
      var local = Object.assign({},nav,{
        state:Object.assign({},nav.state,{params:Object.assign({},nav.state.params,{link:link})}),
        getParam:function (name) {
          return name === 'link' ? link : Reflect.apply(nav.getParam,nav,arguments);
        }
      });
      var content = Object.assign({},props,{navigation:local});
      if (root.KfcFullOverlay.pickerRoute && root.KfcFullOverlay.pickerRoute(id))
        return react.createElement(PackageHost,{react:react,screen:content,id:id,key:id});
      return react.createElement(renderScreen,Object.assign(content,{key:id}));
    }
    function PackageHost(input) {
      var react = input.react;
      var model = react.useState(function () {
        return root.KfcFullOverlay.openPicker(input.id);
      })[0];
      react.useEffect(function () {
        if (!model) return;
        model.start();
        var nav = input.screen.navigation;
        var focus = nav && typeof nav.addListener === 'function' &&
          nav.addListener('didFocus',model.resume);
        var blur = nav && typeof nav.addListener === 'function' &&
          nav.addListener('willBlur',model.pause);
        return function () {
          model.close();
          if (focus && typeof focus.remove === 'function') focus.remove();
          if (blur && typeof blur.remove === 'function') blur.remove();
        };
      },[model]);
      // Edition changes stay in this view. Keep the native screen's own
      // Circle handler, including when All is hosting the installer.
      return react.createElement(prior,input.screen);
    }
    var next = function (props) {
      try {
        var nav = props && props.navigation;
        var link = nav && nav.getParam && nav.getParam('link'), id = libraryId(link);
        var detail = typeof link === 'string' && link.slice(0,9) === 'EMS_VIEW:' ?
          link.slice(9) : link && link.type === 'EMS_VIEW' && link.id;
        var overlay = root.KfcFullOverlay;
        var picker = detail && overlay && overlay.pickerRoute && overlay.pickerRoute(detail);
        if ((id || picker) && nav.state && nav.state.key) {
          var exp = requireStore(2), react = exp && (exp.default || exp);
          if (picker && react && react.useState && react.useEffect && react.createElement)
            return react.createElement(PackageHost,{react:react,screen:props,id:detail,key:nav.state.key+detail});
          if (react && react.useState && react.useEffect && react.createElement)
            return react.createElement(AllHost,{react:react,screen:props,entry:id,link:link,key:nav.state.key+id});
        }
      } catch (_) { errors = bump(errors); }
      return Reflect.apply(renderScreen,this,arguments);
    };
    try {
      exports.default = next;
      if (exports.default !== next) return false;
      exportObject = exports;
      priorComponent = prior;
      wrappedComponent = next;
      state = 3;
      emitStatus();
      return true;
    } catch (_) { errors = bump(errors); return false; }
  }
  function armVisualOnly() {
    if (state !== 0 || !root.Reflect ||
        typeof root.Reflect.apply !== 'function' ||
        !root.__kfcStoreFetchAdapterV1 ||
        !root.__kfcStoreBgsAdapterV1 || !root.KfcFullOverlay) return false;
    state = 1;
    emitStatus();
    return true;
  }
  function captureVisualLoader(req) {
    if (state !== 1 || typeof req !== 'function' || req.s !== 606 ||
        !Array.isArray(req.m) || req.m.length !== 1774 ||
        typeof req.m[1533] !== 'function' || !req.c ||
        !req.c[606] || req.c[606].i !== 606) return false;
    requireStore = req;
    table = req.m;
    state = 2;
    emitStatus();
    if (own(req.c, 1533)) {
      if (!req.c[1533] || req.c[1533].i !== 1533 ||
          !decorate(req.c[1533].exports)) {
        state = 4;
        emitStatus();
      }
      return state === 3;
    }
    priorFactory = table[1533];
    factoryShim = function (module, exports, innerRequire) {
      if (table[1533] === factoryShim) table[1533] = priorFactory;
      var value = Reflect.apply(priorFactory, this,
        [module, exports, innerRequire]);
      if (state === 2 && !decorate(module && module.exports)) {
        state = 4;
        emitStatus();
      }
      return value;
    };
    try {
      table[1533] = factoryShim;
      return table[1533] === factoryShim;
    } catch (_) { errors = bump(errors); state = 4; emitStatus(); return false; }
  }
  function finishBundle() {
    if (state === 1) { state = 4; emitStatus(); }
  }
  function uninstall() {
    if (table && factoryShim && table[1533] === factoryShim)
      try { table[1533] = priorFactory; } catch (_) { errors = bump(errors); }
    if (exportObject && exportObject.default === wrappedComponent)
      try { exportObject.default = priorComponent; }
      catch (_) { errors = bump(errors); }
    hosts.length = 0;
    state = 5;
    emitStatus();
  }
  function status() {
    return {state: state, seen: seen, eligible: eligible, handled: handled,
      delegated: delegated, allMounts:allMounts, localSorts:localSorts, replacements:replacements, allBacks:allBacks, errors: errors};
  }
  root[slot] = {openFromAll:openFromAll, libraryRoute:libraryRoute, sortLibrary:sortLibrary, armVisualOnly: armVisualOnly,
    captureVisualLoader: captureVisualLoader, finishBundle: finishBundle,
    uninstall: uninstall, status: status};
})(typeof globalThis !== 'undefined' ? globalThis : this);
