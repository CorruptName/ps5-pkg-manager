import React, { useState } from 'react';
import { cardKey } from '../utils/cardGroups';

export default function CardGrouping({ title, titles, groups, onJoin, onLeave, onOpen }) {
  const [choosing, setChoosing] = useState(false);
  const [target, setTarget] = useState('');
  const key = cardKey(title);
  const members = groups.find((group) => group.includes(key));
  const available = titles.filter((item) => cardKey(item) !== key && !members?.includes(cardKey(item)));
  const button = 'ps5-focus-item px-3 py-2 bg-white/10 border border-white/20 rounded-[2px] text-sm';
  return <section className="max-w-6xl mx-auto px-4 sm:px-8 mb-6 space-y-3" aria-label="Card grouping">
    <p className="text-sm text-zinc-300">Group cards for display. Different title IDs keep separate installation and compatibility checks.</p>
    <p className="text-xs text-zinc-400">Saved in this browser only.</p>
    {members && <div className="space-y-2">
      <p className="text-amber-300 text-sm">Grouped title IDs — grouping does not confirm DLC compatibility.</p>
      <div className="flex flex-wrap gap-2">{titles.filter((item) => members.includes(cardKey(item))).map((item) =>
        <button key={item.id} className={button} aria-current={item.id === title.id ? 'page' : undefined}
          onClick={() => onOpen(item.id)}>{item.title_name} — {item.title_id} ({item.sourceName})</button>)}</div>
      <button className={button} onClick={() => onLeave(key)}>Ungroup this title</button>
    </div>}
    <button className={button} onClick={() => { setChoosing(!choosing); setTarget(''); }}>Group with…</button>
    {choosing && <div className="flex flex-wrap items-center gap-3">
      <label htmlFor="card-group-target">Group with</label>
      <select id="card-group-target" className={`${button} bg-[#161722] max-w-full`} value={target} onChange={(e) => setTarget(e.target.value)}>
        <option value="">Choose a title…</option>
        {available.map((item) => <option key={item.id} value={cardKey(item)}>{item.title_name} — {item.title_id} ({item.sourceName})</option>)}
      </select>
      <button className={`${button} disabled:opacity-40`} disabled={!target}
        onClick={() => { onJoin(key, target); setChoosing(false); setTarget(''); }}>Group cards</button>
      <button className={button} onClick={() => setChoosing(false)}>Cancel</button>
      {!available.length && <p>No other titles are available on this drive. Try All Sources.</p>}
    </div>}
  </section>;
}
