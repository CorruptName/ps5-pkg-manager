import React from 'react';
import BlurIcon from '../BlurIcon';
import { formatBytes } from '../utils/formatters';
import { groupArtwork } from '../utils/cardGroups';

export default function GroupedTitleCard({ members, onOpenTitle }) {
  const primary = members.find((item) => item.base) || members[0];
  const artwork = groupArtwork(members);
  return <article className="rounded-[2px] p-2.5 border border-cyan-500/40 bg-[#141520] space-y-2">
    <button className="block w-full text-left ps5-focus-item" onClick={() => onOpenTitle(primary.id)}>
      <div className="aspect-square-box bg-black/50 relative overflow-hidden">
        <div className="aspect-square-content">
          {artwork ? <BlurIcon pkg={artwork.imagePkg} alt={artwork.title_name} imgClassName="absolute inset-0 w-full h-full object-cover" />
            : <div className="absolute inset-0 flex items-center justify-center text-zinc-400 text-sm">No artwork available</div>}
        </div>
      </div>
      <h3 className="text-sm font-bold text-white mt-2">{primary.title_name}</h3>
      <span className="text-xs text-zinc-400">and {members.length - 1} grouped {members.length === 2 ? 'title' : 'titles'}</span>
    </button>
    <p className="text-xs font-bold text-amber-300">Grouped card · separate title IDs</p>
    {members.map((member) => <button key={member.id} onClick={() => onOpenTitle(member.id)}
      className="ps5-focus-item block w-full text-left text-xs p-2 border border-white/20 bg-white/5 space-y-1">
      <span className="block font-semibold text-white">{member.title_name}</span>
      <span className="block font-mono text-white">{member.title_id}</span>
      <span className="block text-zinc-300">{[member.base ? 'Base' : '', member.updates.length ? `${member.updates.length} update(s)` : '', member.dlcCount ? `${member.dlcCount} DLC` : ''].filter(Boolean).join(' · ') || 'Other packages'}</span>
      <span className="block text-zinc-400">{member.sourceName} · {formatBytes(member.totalSize)}</span>
      <span className={`block ${member.hasLeftover ? 'text-amber-300' : 'text-zinc-300'}`}>
        {member.hasLeftover ? 'Leftovers reported for this ID' : member.isBaseInstalled ? 'Base installed for this ID' : 'Base not installed for this ID'}
      </span>
    </button>)}
    <p className="text-xs text-zinc-400">Different title IDs. DLC compatibility is not confirmed by grouping.</p>
  </article>;
}
