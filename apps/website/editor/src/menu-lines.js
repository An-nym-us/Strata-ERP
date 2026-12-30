// The menu of the website as rows that are put in order (MenuLines.vue): an entry, and behind it the lines it opens to. Each function
// that changes something gives a new menu and leaves the one it was given as it is.
import { t } from 'studio-kit'

import { newId } from './blocks.js'
import { NARROW } from './menu-fields.js'

export const MOST_ENTRIES = 30 // of the menu: MostEntries in Content.cpp
const LONGEST_ID = 40 // letters: LongestId in apps/studio/Members.h

const linesOf = (entry) => entry.list || []
const behind = (list, after) => list.findIndex(({ id }) => id === after) + 1

// A key for the line at `at` that has none yet: "m1-0", or with the next number that is free.
function freeKey(id, at, known) {
  const key = `${id}-${at}`.slice(-LONGEST_ID)
  if (known.has(key)) {
    return freeKey(id, at + 1, known)
  }
  known.add(key)
  return key
}
// [{ key, under, entry }, ...]: `under` is the key of the entry a line stands under, '' for an entry itself. The key is the id, where a
// line has one of its own.
export function rowsOf(menu) {
  const known = new Set(menu.map(({ id }) => id))
  const hasOwnId = menu.flatMap(linesOf).map(({ id }) => Boolean(id) && !known.has(id) && Boolean(known.add(id)))
  return menu.flatMap((entry) => [
    { key: entry.id, under: '', entry },
    ...linesOf(entry).map((line, at) => ({ key: hasOwnId.shift() ? line.id : freeKey(entry.id, at, known), under: entry.id, entry: line })),
  ])
}
// The menu with the key of each line as its id: so it is the same line before and after a change, also for a picture on its way.
function named(menu) {
  const rows = rowsOf(menu)
  return menu.map((entry) => (linesOf(entry).length ? { ...entry, list: rows.filter(({ under }) => under === entry.id).map(({ key, entry: line }) => ({ ...line, id: key })) } : entry))
}
const rowIn = (menu, key) => rowsOf(menu).find((row) => row.key === key)

// Before which of the rows a line lands that goes to this place, by its number: as many as there are for behind the last one.
export function landsBefore(rows, { under, after }) {
  const before = after || under
  return before ? rows.findLastIndex((row) => row.key === before || (after && row.under === after)) + 1 : 0
}

export const nameOfEntry = ({ title }) => title || t('No words yet')

// ---- moving one ----

// The menu without a row, and without the lines under it.
export function without(menu, key) {
  const stays = ({ id }) => id !== key
  return named(menu).filter(stays).map((entry) => (linesOf(entry).every(stays) ? entry : { ...entry, list: entry.list.filter(stays) }))
}

// Whether the row can go to this place: true, or a sentence why not. Only one that comes from elsewhere needs room there.
export function mayStand(menu, key, { under }) {
  const { entry, under: from } = rowIn(menu, key)
  if (under && linesOf(entry).length) {
    return t('"{0}" opens to more, so it cannot stand under another entry. Take its lines out first.', nameOfEntry(entry))
  }
  if (under === from) {
    return true
  }
  const holder = menu.find(({ id }) => id === under)
  if (holder) {
    return linesOf(holder).length < NARROW.most || t('"{0}" is full.', nameOfEntry(holder))
  }
  return menu.length < MOST_ENTRIES || t('The menu is full: it holds {0} entries.', MOST_ENTRIES)
}

// An entry that leads somewhere itself, and is to open to more. Its own link is not drawn any more then.
const givesOwnPage = (entry) => Boolean(entry.to) && !linesOf(entry).length
// The lines of an entry that gets one more: where that is the first, its own page stands before it.
const linesWithOwn = (entry) => (givesOwnPage(entry) ? [{ id: newId('m'), title: entry.title || '', to: entry.to }] : linesOf(entry))
const wordsAndLink = ({ id, title = '', to = '' }) => ({ id, title, to })

// The menu with the row at this place. What an entry holds and a line does not, or the other way round, goes when it becomes one.
export function movedTo(menu, key, { under, after }) {
  const all = named(menu)
  const row = rowIn(all, key)
  const moved = Boolean(row.under) === Boolean(under) ? row.entry : wordsAndLink(row.entry)
  const rest = without(all, key)
  if (!under) {
    return rest.toSpliced(behind(rest, after), 0, moved)
  }
  return rest.map((entry) => {
    const lines = linesWithOwn(entry)
    return entry.id === under ? { ...entry, list: lines.toSpliced(givesOwnPage(entry) ? 1 : behind(lines, after), 0, moved) } : entry
  })
}

const opensNow = (entry) => t('"{0}" opens a list now. Its own page stands first in it.', nameOfEntry(entry))
// What somebody has to know of a move beside what they see, '' mostly.
export function saidOfMove(menu, key, { under }) {
  const { entry } = rowIn(menu, key)
  if (!under) {
    return entry.art || entry.text ? t('Its picture and words are only shown in a wide list. Undo brings them back.') : ''
  }
  const holder = menu.find(({ id }) => id === under)
  return givesOwnPage(holder) ? opensNow(holder) : ''
}

// ---- changing one ----

// The menu with this changed in a row, null where it is gone.
export function changed(menu, key, more) {
  const row = rowIn(menu, key)
  const change = (list, id) => list.map((one) => (one.id === id ? { ...one, ...more } : one))
  if (!row) {
    return null
  }
  return row.under ? named(menu).map((entry) => (entry.id === row.under ? { ...entry, list: change(entry.list, key) } : entry)) : change(named(menu), key)
}

// The menu with one more entry at its end, or one more line under the entry `under`: { menu, key, said }, `key` that of the new one and
// `said` what somebody has to know of it, '' mostly.
export function added(menu, under = '') {
  const id = newId('m')
  if (!under) {
    return { menu: [...menu, { id, title: t('New entry'), to: '/site' }], key: id, said: '' }
  }
  const holder = menu.find((entry) => entry.id === under)
  const list = [...linesWithOwn(holder), { id, ...NARROW.fresh() }]
  return { menu: named(menu.map((entry) => (entry === holder ? { ...entry, list } : entry))), key: id, said: givesOwnPage(holder) ? opensNow(holder) : '' }
}
// Whether a row still says what a new one does: it takes the name of the page it is made to lead to.
export const isUnnamed = ({ title }) => title === t('New entry') || title === NARROW.fresh().title
