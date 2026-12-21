export const CARD_GROUPS_KEY = 'pkgmgr_card_groups_v1';

export function readCardGroups(storage) {
  try {
    const value = JSON.parse(storage.getItem(CARD_GROUPS_KEY) || '[]');
    if (!Array.isArray(value)) return [];
    const used = new Set();
    return value.filter(Array.isArray).map((group) => group.filter((key) => {
      if (typeof key !== 'string' || !key || used.has(key)) return false;
      used.add(key);
      return true;
    })).filter((group) => group.length > 1);
  } catch (_) { return []; }
}

// Source + title ID is stable between All Sources and an individual drive view.
export function cardKey(title) {
  return JSON.stringify([title.sourceId, title.title_id || title.id]);
}

export function groupArtwork(members) {
  return members.find((member) => member.has_icon && member.imagePkg) || null;
}

export function joinCardGroups(groups, from, to) {
  if (from === to) return groups;
  const members = new Set([to, from]);
  const remaining = groups.filter((group) => {
    if (!group.includes(from) && !group.includes(to)) return true;
    group.forEach((key) => members.add(key));
    return false;
  });
  return [...remaining, [...members]];
}

export function leaveCardGroup(groups, key) {
  return groups.map((group) => group.filter((member) => member !== key))
    .filter((group) => group.length > 1);
}

// Never merge package arrays or installation state. Only collect references to
// the original title groups, which remain the sole inputs to install actions.
export function visualCards(titles, groups) {
  const membership = new Map();
  groups.forEach((group, index) => group.forEach((key) => membership.set(key, index)));
  const cards = [];
  const seen = new Map();
  for (const title of titles) {
    const index = membership.get(cardKey(title));
    if (index === undefined) { cards.push(title); continue; }
    if (!seen.has(index)) {
      const card = { id: `visual:${index}`, visualMembers: [] };
      seen.set(index, card);
      cards.push(card);
    }
    seen.get(index).visualMembers.push(title);
  }
  return cards.map((card) => card.visualMembers?.length === 1 ? card.visualMembers[0] : card);
}

export function matchesCard(card, query) {
  const q = query.trim().toLowerCase();
  if (!q) return true;
  return (card.visualMembers || [card]).some((title) =>
    [title.title_name, title.title_id, ...title.items.map((pkg) =>
      [pkg.title_name, pkg.title_id, pkg.content_id, pkg.app_version, pkg.pkg_type,
        JSON.stringify(pkg.localized_titles || {})].join(' '))]
      .some((value) => String(value || '').toLowerCase().includes(q)));
}
