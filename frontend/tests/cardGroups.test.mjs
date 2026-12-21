import test from 'node:test';
import assert from 'node:assert/strict';
import { cardKey, joinCardGroups, leaveCardGroup, visualCards, matchesCard, readCardGroups, groupArtwork } from '../src/utils/cardGroups.js';

const title = (id, source = 'nas', extra = {}) => ({ id, title_id: id, sourceId: source,
  title_name: id, items: [], ...extra });

test('group artwork skips DLC without an icon and uses the first available image', () => {
  const dlc = title('dlc', 'nas', { imagePkg: { path: 'dlc.pkg' }, has_icon: false });
  const base = title('base', 'nas', { imagePkg: { path: 'base.pkg' }, has_icon: true });
  const other = title('other', 'nas', { imagePkg: { path: 'other.pkg' }, has_icon: true });
  assert.strictEqual(groupArtwork([dlc, base, other]), base);
  assert.strictEqual(groupArtwork([other, base]), other);
  assert.equal(groupArtwork([dlc]), null);
});

test('RDR2 display grouping preserves separate package eligibility and IDs', () => {
  const base = title('CUSA03041', 'nas', { base: { can_install: false }, isBaseInstalled: true });
  const dlc = title('CUSA08519', 'nas', { dlcs: [{ can_install: false, has_leftover: true }], isBaseInstalled: false });
  const before = JSON.stringify([base, dlc]);
  const groups = joinCardGroups([], cardKey(dlc), cardKey(base));
  const cards = visualCards([base, dlc], groups);
  assert.equal(cards.length, 1);
  assert.strictEqual(cards[0].visualMembers[0], base);
  assert.strictEqual(cards[0].visualMembers[1], dlc);
  assert.equal(cards[0].base, undefined);
  assert.equal(JSON.stringify([base, dlc]), before);
});

test('group identity survives individual-drive versus All Sources routes', () => {
  const a = title('CUSA03041');
  assert.equal(cardKey(a), cardKey({ ...a, id: 'CUSA03041__nas' }));
  assert.notEqual(cardKey(a), cardKey({ ...a, sourceId: 'usb0' }));
});

test('joining existing groups and ungrouping never duplicates or loses members', () => {
  const joined = joinCardGroups([['a', 'b'], ['c', 'd']], 'b', 'c');
  assert.equal(joined.length, 1);
  assert.deepEqual([...joined[0]].sort(), ['a', 'b', 'c', 'd']);
  assert.deepEqual(leaveCardGroup(joined, 'c')[0].sort(), ['a', 'b', 'd']);
  assert.deepEqual(leaveCardGroup([['a', 'b']], 'a'), []);
});

test('missing sources retain preferences and do not hide the remaining title', () => {
  const a = title('a'); const b = title('b');
  const groups = [[cardKey(a), cardKey(b)]];
  assert.deepEqual(visualCards([a], groups), [a]);
  assert.equal(groups[0].length, 2);
  assert.equal(visualCards([a,b], groups)[0].visualMembers.length, 2);
});

test('search by either ID or localized DLC name keeps the whole visual group', () => {
  const a = title('CUSA03041');
  const b = title('CUSA08519', 'nas', { items: [{ localized_titles: { fr: 'Bonus spécial' } }] });
  const card = visualCards([a,b], [[cardKey(a), cardKey(b)]])[0];
  assert.equal(matchesCard(card, 'CUSA08519'), true);
  assert.equal(matchesCard(card, 'bonus spécial'), true);
  assert.equal(matchesCard(card, 'absent'), false);
  assert.equal(card.visualMembers.length, 2);
});

test('stored preferences handle malformed or unavailable browser storage', () => {
  assert.deepEqual(readCardGroups({ getItem: () => '{broken' }), []);
  assert.deepEqual(readCardGroups({ getItem: () => { throw Error('denied'); } }), []);
  assert.deepEqual(readCardGroups({ getItem: () => JSON.stringify([['a','b','a'], null, ['c', 3, 'd']]) }), [['a','b'],['c','d']]);
});
