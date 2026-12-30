"use strict";
const {defaultLayout, PREVIEW_SHELVES} = require("./native-store-layout");
const {validateDraft} = require("./native-store-layout-v2");

// Physical slots from native-store-stock-shape.json, in the original tab order.
// The style travels as a stable section ID within the existing V2 schema.
const styles = {
  LATEST: ["carousel", "billboard", "shelf", "mosaic", "shelf", "pair", "billboard",
    "shelf", "shelf", "shelf", "shelf", "shelf", "links"],
  CLLCTNS: ["posters", "mosaic", "spotlight", "shelf", "mosaic", "shelf", "links"],
  DEALS: ["trio", "duo", "billboard", "shelf", "grid", "links"],
  SUBSCRIPTIONS: ["campaign", "campaign", "campaign", "campaign", "shelf", "shelf", "links"],
  BROWSE: ["discover", "grid"]
};

function originalPreset() {
  const stock = defaultLayout();
  const offsets = {};
  const tabs = stock.tabs.map(tab => {
    const slots = stock.sections.filter(s => s.key.startsWith(tab.id + "/"));
    if (slots.length !== styles[tab.id].length) throw Error("Original slot mismatch");
    return {...tab, id: "original-" + tab.id.toLowerCase(), sections: slots.map((slot, i) => {
      const {key, ...fields} = slot;
      const rule = PREVIEW_SHELVES[key], style = styles[tab.id][i];
      const id = "original-" + style + "-" + key.split("/")[1].toLowerCase().replace("+", "plus").replace(/_/g, "-");
      if (rule.offset) offsets[id] = rule.offset;
      const type = style === "grid" ? "grid" : style === "carousel" ? "hero" :
        ["billboard", "campaign", "spotlight", "pair"].includes(style) ? "banner" : "shelf";
      const columns = {carousel:6, grid:5, mosaic:6, trio:3, duo:2}[style] || 4;
      return {...fields, id, type, pool:rule.pool, limit:rule.limit || null,
        layout:{width:"full", height:"standard", columns}};
    })};
  });
  return {layout:validateDraft({version:2,tabs}), offsets};
}
module.exports = {originalPreset};
