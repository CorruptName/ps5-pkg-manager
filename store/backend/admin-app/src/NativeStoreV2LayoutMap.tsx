import type { NativeStoreProduct, NativeStoreV2PreviewTab, NativeStoreV2Section, NativeStoreV2Tab } from './api';
import {useState} from 'react';
import { originalBadge, originalLandingItems, originalScene, originalArtUrl, v2Geometry, v2FitArtwork, v2PanelX, v2Text } from '../../../shared/native-layout-geometry.mjs';
import type { OriginalScene, Rect } from '../../../shared/native-layout-geometry.mjs';
const spans = { full: 6, half: 3, third: 2 };
function art(game: NativeStoreProduct, section: NativeStoreV2Section, card: boolean) {
  const {coverUrl: cover, heroUrl: hero, campaignUrl: campaign, tileUrl: tile} = game;
  const choices = section.artworkMode === 'cover' ? [cover, tile, campaign, hero] :
    section.artworkMode === 'hero' ? [hero, campaign, tile, cover] :
    section.artworkMode === 'campaign' ? [campaign, hero, tile, cover] :
    card ? [tile, campaign, cover, hero] : [campaign, hero, tile, cover];
  const url = choices.find(Boolean) || '';
  return {url, ratio: url === cover ? 1 : url === hero ? 16 / 9 : url === tile ? 370 / 209 : 1576 / 600};
}
function Text({value, box, size}: {value: string; box: Rect | null; size: number}) {
  if (!box || !value) return null;
  return <foreignObject {...box}><div style={{fontSize: size, lineHeight: 1.2,
    color: '#fff', overflow: 'hidden', height: '100%', overflowWrap: 'anywhere'}}>
    {v2Text(value, box, size)}</div></foreignObject>;
}
function OriginalPanel({scene, section}: {scene: OriginalScene; section: NativeStoreV2PreviewTab['sections'][number]}) {
  const [slide, setSlide] = useState(1);
  const active = slide <= section.items.length ? slide : 1;
  return <>{scene.slots.map((slot, i) => {
    const game = section.items[slot.variant === 'stage' ? active - 1 : slot.index];
    const {x, y, width, height, preview} = slot;
    const box = {x,y,width,height};
    if (slot.kind === 'art') {
      const url = originalArtUrl(game.coverUrl || art(game, section, false).url, slot.variant);
      const badge = originalBadge(slot,game.platformBadge);
      return <g key={i} tabIndex={preview ? 0 : undefined} aria-label={game.name}
        onMouseEnter={() => preview && setSlide(preview)} onFocus={() => preview && setSlide(preview)}
        onClick={() => preview && setSlide(preview)} style={{cursor: preview ? 'pointer' : undefined}}>
        <image href={url} {...box} preserveAspectRatio="xMidYMid slice" />
        {badge && <image href={'/api/art/platform/'+game.platformBadge+'.png'} {...badge} />}
        {preview === active && <rect {...box} fill="none" stroke="white" strokeWidth={5} />}
      </g>;
    }
    if (slot.kind === 'button') return <text key={i} x={x} y={y + height / 2 + 10}
      fill="white" fontSize={30} fontWeight={400}>{slot.label}</text>;
    const value = slot.kind === 'title' ? section.title : slot.kind === 'summary' ? game.description :
      slot.kind === 'caption' ? game.titleName || game.name : game.name;
    return <Text key={i} value={value} box={box} size={(slot.kind === 'title' || slot.kind === 'name') && height >= 56 ? 46 : 30} />;
  })}</>;
}
function Panel({section}: {section: NativeStoreV2PreviewTab['sections'][number]}) {
  const g = v2Geometry(section, section.items.length);
  const image = (game: NativeStoreProduct, box: Rect, card: boolean) => {
    const a = art(game, section, card);
    return <image href={a.url} {...v2FitArtwork(box, a.ratio)} preserveAspectRatio="xMidYMid meet" />;
  };
  return <>
    <Text value={section.title} box={g.title} size={g.titleFont} />
    {g.image && section.featured ? <>
      {image(section.featured, g.image, false)}
      <Text value={section.headline || section.featured.name} box={g.headline} size={g.headlineFont} />
      <Text value={section.summary || section.featured.description} box={g.summary} size={g.textFont} />
    </> : <>
      <Text value={section.summary} box={g.summary} size={g.textFont} />
      {g.cards.map(card => <g key={card.index}>
        {image(section.items[card.index], card.image, true)}
        <Text value={section.items[card.index].name} box={card.caption} size={g.textFont} />
      </g>)}
    </>}
    {g.buttons.map(button => <g key={button.role}>
      <rect x={button.x} y={button.y} width={button.width} height={button.height} fill="#232428" rx={36} />
      <text x={button.x + button.width / 2} y={button.y + 46} textAnchor="middle" fill="white" fontSize={30} fontWeight={600}>{button.label}</text>
    </g>)}
  </>;
}
export default function NativeStoreV2LayoutMap({ tab, preview, selectedSectionId, catalog,
  onSelect, readOnly = false }: { tab?: NativeStoreV2Tab; preview?: NativeStoreV2PreviewTab;
  catalog?: NativeStoreProduct[]; readOnly?: boolean; selectedSectionId?: string; onSelect: (id: string) => void }) {
  if (!tab) return null;
  const rows: Array<Array<{section: NativeStoreV2PreviewTab['sections'][number]; start: number}>> = [];
  let used = 6;
  for (const section of preview?.sections || []) {
    if (!section.visible || !section.items.length) continue;
    const span = spans[section.layout.width];
    if (used + span > 6) { rows.push([]); used = 0; }
    rows[rows.length - 1].push({section, start: used}); used += span;
  }
  return <div className="surface-panel native-store-v2-layout-map">
    <div className="native-store-heading"><h3>{tab.label} layout</h3>
      <span>{tab.sections.length} sections · {tab.visible ? 'Shown' : 'Hidden tab'}</span></div>
    <p>{readOnly ? 'Layout using the live catalog.' : 'Select a section to edit.'} Empty or hidden sections are omitted. Scroll inside the preview to see later rows.</p>
    {!readOnly && <div className="panel-actions">{tab.sections.map(section => <button type="button" key={section.id}
      className={`btn btn-small ${section.id === selectedSectionId ? 'btn-primary' : 'btn-soft'}`}
      onClick={() => onSelect(section.id)}>{section.title}{!section.visible ? ' (hidden)' : ''}</button>)}</div>}
    <div style={{aspectRatio: '16 / 9', overflow: 'auto', marginTop: 16, background: 'linear-gradient(140deg,#050608,#16151b)', fontFamily: 'Segoe UI, sans-serif', fontWeight: 300}}>
      {!preview && <p className="empty">Waiting for a valid draft preview.</p>}
      {preview && !rows.length && <p className="empty">No matching games to display.</p>}
      <svg viewBox="0 0 1920 256" style={{display: 'block', width: '100%'}} aria-hidden="true">
        <text x="172" y="98" fill="white" fontSize="30">PlayStation Store</text>
        <text x="172" y="174" fill="white" fontSize="30">{tab.label}</text>
      </svg>
      {rows.map((row, index) => {
        const first = row[0].section;
        const original = readOnly && tab.id.startsWith('original-') && row.length === 1;
        const items = original ? originalLandingItems(first.items,catalog) : first.items;
        const scene = original && originalScene(first, items.length, first.items.length);
        if (scene) return <svg key={first.id} aria-label={first.title} viewBox={`0 0 1920 ${scene.height + 64}`}
          style={{display:'block', width:'100%'}}>
          <OriginalPanel section={{...first,items}} scene={scene} />
        </svg>;
        return <svg key={index} role="img" aria-label={`${tab.label} console row ${index + 1}`}
        viewBox={`0 0 1920 ${Math.max(...row.map(({section}) => v2Geometry(section, section.items.length).height)) + 64}`}
        style={{display: 'block', width: '100%'}}>
        {row.map(({section, start}) => <g key={section.id} transform={`translate(${172 + v2PanelX(start)},0)`}>
          <Panel section={section} />
        </g>)}
      </svg>; })}
    </div>
  </div>;
}
