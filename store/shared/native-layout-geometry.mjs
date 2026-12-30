// Shared by the native scene generator and the admin SVG preview.
export function v2PanelWidth(width) {
  return {full: 1576, half: 776, third: 509}[width];
}
export function v2PanelX(start) { return Math.round(start * 1600 / 6); }
export function v2FitArtwork(box, ratio) {
  ratio = Number(ratio);
  if (!isFinite(ratio) || ratio <= 0) ratio = 1;
  var width = Math.min(box.width, Math.floor(box.height * ratio));
  var height = Math.min(box.height, Math.floor(width / ratio));
  width = Math.max(1, width); height = Math.max(1, height);
  return {x: box.x + Math.floor((box.width - width) / 2),
    y: box.y + Math.floor((box.height - height) / 2), width: width, height: height};
}
export function v2Text(value, box, fontSize) {
  value = String(value || '');
  var columns = Math.max(3, Math.floor(box.width / (fontSize * 0.55)));
  var rows = Math.max(1, Math.floor(box.height / (fontSize * 1.2)));
  var limit = Math.min(280, columns * rows);
  if (value.length <= limit) return value;
  var cut = value.lastIndexOf(' ', limit - 3);
  return value.slice(0, cut > 0 ? cut : limit - 3).replace(/\s+$/, '') + '...';
}
export function v2Geometry(section, itemCount) {
  var width = v2PanelWidth(section.layout.width);
  var campaign = section.type === 'hero' || section.type === 'banner';
  var title = {x: 0, y: 16, width: width, height: 48};
  var result = {width: width, height: 0, title: title, cards: [], buttons: [],
    image: null, headline: null, summary: null,
    titleFont: 36, headlineFont: width < 700 ? 28 : 36, textFont: 24};
  if (campaign) {
    var height = (section.type === 'hero' ?
      {compact: 360, standard: 440, tall: 520} :
      {compact: 280, standard: 320, tall: 384})[section.layout.height];
    var imageWidth = Math.floor(width * 0.46);
    var textWidth = width - imageWidth - 32;
    var headlineHeight = section.type === 'hero' ? 96 : 72;
    result.height = height;
    result.image = {x: width - imageWidth, y: 84, width: imageWidth, height: height - 108};
    result.headline = {x: 0, y: 84, width: textWidth, height: headlineHeight};
    if (width >= 700) result.summary = {x: 0, y: 92 + headlineHeight,
      width: textWidth, height: Math.max(30, height - 180 - headlineHeight)};
    var buttonWidth = Math.min(280, textWidth);
    result.buttons.push({role: 'campaign-action', label: 'View package',
      x: 0, y: height - 72, width: buttonWidth, height: 72});
    if (textWidth >= 576) result.buttons.push({role: 'campaign-browse', label: 'Browse all',
      x: buttonWidth + 16, y: height - 72, width: Math.min(280, textWidth - buttonWidth - 16), height: 72});
    return result;
  }
  var columns = section.layout.columns;
  var rows = section.type === 'shelf' ? 1 : {compact: 1, standard: 2, tall: 3}[section.layout.height];
  var gap = 20;
  var cellWidth = Math.floor((width - gap * (columns - 1)) / columns);
  var top = section.summary ? 136 : 84;
  if (section.summary) result.summary = {x: 0, y: 76, width: width, height: 40};
  var wantedSide = {compact: 192, standard: 248, tall: 320}[section.layout.height];
  // Multi-row grids remain within the native content viewport.
  var side = Math.min(cellWidth, wantedSide, Math.floor((800 - top - 112) / rows) - 64);
  side = Math.max(32, side);
  var visible = Math.min(itemCount, columns * rows);
  var usedRows = Math.max(1, Math.ceil(visible / columns));
  var pitch = side + 64;
  for (var i = 0; i < visible; i++) {
    var x = (i % columns) * (cellWidth + gap) + Math.floor((cellWidth - side) / 2);
    var y = top + Math.floor(i / columns) * pitch;
    result.cards.push({index: i, image: {x: x, y: y, width: side, height: side},
      caption: {x: x, y: y + side + 8, width: side, height: 48}});
  }
  var buttonY = top + usedRows * pitch + 12;
  result.buttons.push({role: 'browse-all', label: 'Browse packages',
    x: 0, y: buttonY, width: Math.min(346, width), height: 72});
  result.height = buttonY + 80;
  return result;
}

// Original is a fixed, full-width V2 preset. All coordinates are in the
// 1920-wide Store canvas, including the 172px gutter on each side.
// Leave category pagination unchanged. Deduplicate only the visible cards,
// preferring a base package when its group also contains updates or add-ons.
export function originalLandingItems(items, catalog) {
  var cards = [], byGame = Object.create(null), versions = Object.create(null);
  var all = catalog || items;
  for (var j=0; j<all.length; ++j) {
    var p = all[j], title = p.titleName || p.titleGroup || p.id;
    if ((p.packageKind || p.kind) !== 'base') continue;
    var platforms = p.targetPlatforms || p.platforms || [];
    var editions = versions[title] || (versions[title] = {});
    if (platforms.indexOf('PS5') >= 0 && !editions.ps5) editions.ps5 = p;
    if (platforms.indexOf('PS4') >= 0 && !editions.ps4) editions.ps4 = p;
  }
  for (var i=0; i<items.length; ++i) {
    var product = items[i], key = product.titleName || product.titleGroup || product.id;
    if (byGame[key]) continue;
    byGame[key] = true;
    var available = versions[key] || {};
    var mixed = available.ps4 && available.ps5 && available.ps4.id !== available.ps5.id;
    var base = available.ps5 || available.ps4;
    if (base && base.titleGroup === product.titleGroup) product = base;
    var targets = product.targetPlatforms || product.platforms || [];
    cards.push({...product, platformBadge: mixed ? 'both' :
      targets.indexOf('PS5') >= 0 ? 'ps5' : targets.indexOf('PS4') >= 0 ? 'ps4' : '',
      editions: mixed ? [available.ps5, available.ps4] : null});
  }
  return cards;
}

// Keep platform marks independent of the cached source art and of focus.
export function originalBadge(slot, mark) {
  if (!mark || slot.kind !== 'art') return null;
  var height, x, y;
  if (slot.focus) {
    height = Math.max(30, Math.min(50, Math.round(slot.width * 0.115)));
    var inset = Math.round(slot.width * 0.06);
    x = slot.x + inset;
    y = slot.y + slot.height - inset - height;
  } else if (slot.variant === 'campaign' || slot.variant === 'billboard') {
    height = 38; x = 236; y = 12;
  } else return null;
  return {x, y, width: Math.round(height * (mark === 'both' ? 200 : 100) / 44), height};
}
export function originalScene(section, count, packageCount) {
  var match = /^original-([a-z]+)-/.exec(section.id);
  if (!match || !count || section.layout.width !== 'full') return null;
  var style = match[1], slots = [], height, i, x, y, n;
  function add(kind, index, x, y, width, height, options) {
    slots.push({kind, index, x, y, width, height, ...options});
  }
  function browse(x, y) {
    add('button', 0, x, y, 220, 48, {label:'Browse all \u203a', browse:true, focus:true});
  }
  if (style === 'carousel') {
    n = Math.min(6, count);
    // The local renderer paints all group members. Use just one backdrop.
    height = 740;
    add('art', 0, 0, 0, 1920, 648, {variant:'stage'});
    add('title', 0, 172, 176, 724, 114);
    for (i = 0; i < n; i++) {
      x = 172 + i * 268;
      add('art', i, x, 515, 236, 133, {variant:'tile', focus:true, preview:n > 1 ? i + 1 : 0});
      add('caption', i, x, 660, 236, 80);
    }
  } else if (style === 'pair' && count > 1) {
    // Two independent selections. Neither action depends on the native
    // group switch that can leave shared text and links on the first game.
    height = 578;
    add('art', 0, 0, 0, 1920, height, {variant:'pair'});
    add('title', 0, 172, 52, 1576, 64);
    for (i = 0; i < 2; i++) {
      x = 172 + i * 804;
      add('art', i, x, 148, 370, 370, {focus:true, variant:'square'});
      add('name', i, x + 402, 148, 370, 170);
      add('summary', i, x + 402, 326, 370, 86);
      add('button', i, x + 402, 456, 258, 48, {label:'View package \u203a', focus:true});
    }
  } else if (['billboard','pair','spotlight','campaign'].indexOf(style) !== -1) {
    var short = style === 'billboard';
    height = short ? 418 : 658;
    add('art', 0, 0, 0, 1920, height, {variant: short ? 'billboard' : 'campaign'});
    add('title', 0, 236, short ? 62 : 110, 660, 58);
    add('name', 0, 236, short ? 136 : 202, 652, 124);
    if (!short) add('summary', 0, 236, 340, 644, 128);
    y = short ? 298 : 506;
    add('button', 0, 236, y, 258, 48, {label:'View package \u203a', focus:true});
    if (count > 1) browse(530, y);
  } else {
    var limit = {mosaic:6, shelf:4, links:4, posters:4, trio:3, duo:2, grid:10, discover:4}[style];
    if (!limit) return null;
    // Compact text links have their own focus box with clearance above the cards.
    var headerAction = (count > limit || packageCount > count) && style !== 'grid' && style !== 'links';
    var top = style === 'links' ? 0 : headerAction ? 80 : 58;
    if (top) add('title', 0, 172, 0, 1198, 58);
    n = Math.min(count, limit);
    for (i = 0; i < n; i++) {
      var w = 370, h = 370, variant = 'square';
      x = 172 + i * 402; y = top;
      if (style === 'mosaic') {
        // Fill both large anchor tiles before filling their two satellites.
        x = 172 + (i % 2) * 804 + (i < 2 ? 0 : 536);
        y += i >= 4 ? 268 : 0;
        w = h = i < 2 ? 504 : 236;
      } else if (style === 'posters') { h = 555; variant = 'poster'; }
      else if (style === 'trio') { x = 172 + i * 536; w = h = 504; }
      else if (style === 'duo') { x = 172 + i * 804; w = 772; h = 579; variant = 'duo'; }
      else if (style === 'grid') {
        x = 172 + (i % 5) * 320; y += Math.floor(i / 5) * 320; w = h = 296;
      } else if (style === 'discover') {
        h = 209; variant = 'tile';
        add('caption', i, x, y + h + 8, w, 80);
      }
      if (style === 'shelf') add('caption', i, x, y + h + 10, w, 76);
      add('art', i, x, y, w, h, {focus:true, variant});
      height = Math.max(height || 0, y + h + (style === 'discover' ? 88 : style === 'shelf' ? 86 : 0));
    }
    if (style === 'links' || style === 'grid') {
      browse(172, height + 20); height += 72;
    } else if (headerAction) browse(1528, 6);
  }
  return {height, slots};
}

export function originalArtUrl(url, variant) {
  return variant && /\/api\/art\/pkgmgr-[a-f0-9]{24}\.png$/i.test(url)
    ? url + (variant === 'poster' ? '?v=22' : '?v=21') + '&original=' + variant : url;
}
