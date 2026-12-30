/* Opt-in diagnostics only. No requests, module loads, or Store actions. */
(function (root) {
  'use strict';
  if (root.__kfcStoreDiagnosticsV1) return;
  var count = 0;
  // Separate simultaneous home, Store, and standalone grid samples.
  var instance = Date.now().toString(36).slice(-6) + '-' + Math.random().toString(36).slice(2,6);
  // Store bootstrap may replace console.log after the native bridge works.
  // Keep the original receiver and function without altering global logging.
  var consoleReceiver = root.console;
  var consoleLog = consoleReceiver && consoleReceiver.log;
  var apply = Reflect.apply;
  function clean(value) {
    var text;
    try { text = String(value || ''); } catch (_) { return '<unreadable>'; }
    return text.replace(/https?:\/\/[^\s"'<>]+/gi, '<url>')
      .replace(/\b(?:Bearer\s+\S+|kfcs_[A-Za-z0-9_-]+|kfcd_[A-Za-z0-9_-]+)/g, '<redacted>')
      .replace(/[^\x20-\x7e]/g, ' ').slice(0, 240);
  }
  function status(name) {
    try {
      var source = root[name], output = {};
      if (!source || typeof source.status !== 'function') return null;
      var input = source.status();
      // Copy counters and flags only; do not include account IDs or payloads.
      for (var key in input) if (Object.prototype.hasOwnProperty.call(input, key)) {
        if (typeof input[key] === 'boolean' ||
            (typeof input[key] === 'number' && isFinite(input[key]))) output[key] = input[key];
      }
      if (name === 'KfcFullOverlay' && input.lastError) output.lastError = clean(input.lastError);
      return output;
    } catch (_) { return {statusFailed: true}; }
  }
  // Record the first occurrence of each control path immediately, before
  // a fallback navigation can tear down this JS instance.
  var sortSeen = Object.create(null);
  function sort(stage,shape) {
    try {
      if (sortSeen[stage] || count >= 32 || typeof consoleLog !== 'function') return;
      sortSeen[stage] = true;
      var record = {instance:instance,seq:++count,stage:'all-'+clean(stage)};
      if (shape && /^[A-Za-z,]+$/.test(shape)) record.fields = shape.slice(0,160);
      apply(consoleLog, consoleReceiver, ['kfcdiag1|' + JSON.stringify(record)]);
    } catch (_) {}
  }
  // A deep link may start a fresh instance. These intermediate boot
  // records would otherwise displace the control and Back events.
  var redundantBoot = /^(?:bgs-decorated|bgs-load-start|bgs-call:string:storeExperience|bgs-overlay-active)$/;
  function report(stage, error) {
    try {
      if (count >= 32 || typeof consoleLog !== 'function' || (!error && redundantBoot.test(stage))) return;
      // A session can start many JS contexts. Keep their startup records
      // small so later focus and sort samples fit the 32 KiB diagnostic log.
      var value = {instance: instance, seq: ++count, stage: clean(stage)};
      if (/^bgs-local-cache-(check|property-[01])$/.test(stage)) {
        if (error) value.error = {name:clean(error.name),message:clean(error.message || error)};
        apply(consoleLog,consoleReceiver,['kfcdiag1|' + JSON.stringify(value)]);
        return;
      }
      var b = status('__kfcStoreBgsAdapterV1');
      if (b) value.bgs = b.statusFailed || stage === "bgs-local-cache-failed" ? b : {state:b.state,bgsCalls:b.bgsCalls,active:b.fullOverlayConfirmed,errors:b.errors};
      var overlay = status('KfcFullOverlay');
      if (overlay) value.overlay = {active:overlay.active,localFallback:overlay.localFallback,
        detailViews:overlay.detailViews,lastError:overlay.lastError};
      if (stage.indexOf('after-') === 0 && overlay && overlay.active) {
        var c = status('__kfcStoreCatalogAdapterV1');
        if (c) value.catalog = {calls:c.syntheticCalls,products:c.completeCategoryProducts,errors:c.errors};
        var image = status('__kfcStoreImageAdapterV1');
        if (image && !image.statusFailed) {
          var info = root.__kfcStoreImageAdapterV1.status();
          value.image = {gridField:clean(info.gridField),liveSorts:image.liveSorts,
            fallback:image.sortFallbacks,binds:image.controlBinds,presses:image.controlPresses,
            local:image.localPress,slides:image.focusedSlides,tiles:image.recoveredTiles,errors:image.errors};
        }
        var host = status('__kfcStoreSearchBackAdapterV1');
        if (host) value.screen = {state:host.state,seen:host.seen,mounts:host.allMounts,
          local:host.localSorts,replace:host.replacements,back:host.allBacks,errors:host.errors};
        var nav = status('__kfcStoreNavigationAdapterV1');
        if (nav) value.navigation = {state:nav.state,sorts:nav.sortActions,errors:nav.errors};
      }
      if (error) value.error = {name: clean(error.name), message: clean(error.message || error)};
      var json = JSON.stringify(value);
      if (json.length <= 3000) apply(consoleLog, consoleReceiver, ['kfcdiag1|' + json]);
    } catch (_) { /* Diagnostics must never replace the original error. */ }
  }
  function sample() {
    report('bundle-return');
    if (typeof root.setTimeout === 'function') {
      [1000, 5000, 15000].forEach(function (ms) {
        root.setTimeout(function () { report('after-' + ms + 'ms'); }, ms);
      });
    }
  }
  var tracking = false;
  function trackLibrary() {
    if (tracking || typeof root.setTimeout !== 'function') return;
    tracking = true;
    [30000,60000,120000,240000].forEach(function (ms) {
      root.setTimeout(function () { report('after-'+ms+'ms'); },ms);
    });
  }
  root.__kfcStoreDiagnosticsV1 = {report: report, sort:sort, sample: sample, trackLibrary:trackLibrary};
  report('diagnostics-ready');
})(typeof globalThis !== 'undefined' ? globalThis : this);
