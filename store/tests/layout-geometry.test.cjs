const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
test('shared geometry contains all sections and preserves artwork proportions', async () => {
  const {v2Geometry, v2FitArtwork, v2PanelX, v2PanelWidth} = await import('../shared/native-layout-geometry.mjs');
  for (const width of ['full','half','third']) for (const height of ['compact','standard','tall'])
    for (const type of ['hero','banner','shelf','grid']) for (const columns of [2,3,4,5,6])
      for (const summary of ['', 'Description']) {
        const g = v2Geometry({type, summary, layout:{width,height,columns}}, 1000);
        assert.ok(g.height <= 800);
        const boxes = [g.title,g.image,g.headline,g.summary,...g.buttons,...g.cards.flatMap(c=>[c.image,c.caption])].filter(Boolean);
        for (const b of boxes) {
          assert.ok(b.x >= 0 && b.y >= 0 && b.width > 0 && b.height > 0);
          assert.ok(b.x+b.width <= g.width && b.y+b.height <= g.height, JSON.stringify({type,width,height,columns,b,g}));
        }
        for (const b of [g.image,...g.cards.map(c=>c.image)].filter(Boolean)) for(const ratio of [1,16/9,1576/600,2/3]) {
          const a=v2FitArtwork(b,ratio);
          assert.ok(a.x>=b.x && a.y>=b.y && a.x+a.width<=b.x+b.width && a.y+a.height<=b.y+b.height);
          assert.ok(Math.abs(a.width-a.height*ratio)<=ratio+1);
        }
      }
  assert.equal(v2PanelX(4)+v2PanelWidth('third'),1576);
  assert.ok(v2Geometry({type:'shelf',layout:{width:'full',height:'standard',columns:6}},6).height < 500);
});
test('previous default seed matches the published R13 layout; new defaults include featured art', () => {
  const {defaultLayout}=require('../backend/src/native-store-layout');
  const {seedDraft,previousSeedDraft}=require('../backend/src/native-store-layout-v2');
  const previous=previousSeedDraft(defaultLayout());
  const capture=require('node:path').join(__dirname,'../../build/store-tests/r13-live/published-layout.json');
  if(fs.existsSync(capture)) assert.deepEqual(previous,JSON.parse(fs.readFileSync(capture,'utf8')));
  const sections=seedDraft(defaultLayout()).tabs[0].sections;
  assert.ok(sections.some(s=>s.type==='hero'));
  assert.ok(sections.some(s=>s.type==='banner'));
});

test('Original owns its 35 stock slots and respects the native viewport', async () => {
  const {originalScene, originalArtUrl} = await import('../shared/native-layout-geometry.mjs');
  const {originalPreset} = require('../backend/src/native-store-original');
  const stock = require('../backend/src/native-store-stock-shape.json');
  const {layout} = originalPreset();
  const sections = layout.tabs.flatMap(t => t.sections);
  assert.equal(sections.length,35);
  assert.equal(originalScene({...sections[0], id:'custom'}, 6), null);
  assert.equal(originalArtUrl('/api/art/kfc-placeholder-v1.png','stage'), '/api/art/kfc-placeholder-v1.png');
  for (const s of sections) {
    for (const count of [1,2,5,6,12,1000]) {
      const {height,slots} = originalScene(s,count);
      assert.ok(height<=824 && slots.length<=44 && slots.some(t=>t.focus));
      for (const t of slots) {
        if (t.kind === 'button') {
          assert.ok(t.height === 48 && t.width <= 258);
          for (const card of slots.filter(a => a.kind === 'art' && a.focus))
            assert.ok(t.x+t.width <= card.x || card.x+card.width <= t.x ||
              t.y+t.height+16 <= card.y || card.y+card.height+16 <= t.y, s.id);
        }
        assert.ok(t.index<count && t.x >= 0 && t.y >= 0 && t.width>0 && t.height>0);
        assert.ok(t.x+t.width<=1920 && t.y+t.height<=height, s.id);
      }
    }
  }
  const rect = t => [t.x ?? t.offsetX,t.y ?? t.offsetY,t.width,t.height];
  const thumbs = originalScene(sections[0],6).slots.filter(t=>t.preview);
  const reference = stock.views[0].children.filter(c=>c.attributes?.previewLink).sort((a,b)=>a.offsetX-b.offsetX);
  assert.deepEqual(thumbs.map(rect),reference.map(rect));
  assert.equal(originalScene(sections[1],1).height,stock.views[1].attributes.height);
  assert.equal(originalScene(sections[3],6).height,562);
  assert.equal(originalScene(sections[2],4).height,514);
});
