// A part of a list shown by its places: "100-500" typed in the counter shows the 100th to the 500th of all the records the list
// finds, in the order it has, and the arrows go on by as many. It is a window like the one every list has (longlist.js) that
// ends earlier: what is picked, deleted or put in a file is what is in it, and never a record beyond.
import { computed } from 'vue'

import { api } from '../server/api.js'
import { formatNumber } from '../server/moments.js'
import { readNumber } from '../search/offers.js'
import { t } from '../shared/texts.js'
import { CHUNK, lengthOf, MOST, newStretch } from './longlist.js'

const MOST_PLACES = 4000000000 // as far down as the server counts to a place

// The places somebody typed, "100-500" or "500" for one record, as { from: how many stand before the first, size }. Null for what
// names no place: a word, nothing, 0.
export function readRange(text) {
  const said = String(text).split(/\s*[-\u2013\u2014]\s*/u).map(readNumber)
  if (said.length > 2 || !said.every((place) => Number.isInteger(place) && place > 0)) {
    return null
  }
  const [first, last] = [Math.min(...said), Math.max(...said)].map((place) => Math.min(place, MOST_PLACES))
  return { from: first - 1, size: last - first + 1 }
}

export const textOfRange = ({ from, size }) => (size === 1 ? String(from + 1) : `${from + 1}-${from + size}`)
// How it reads in the counter.
export const placesShown = (first, last) => (last === first + 1 ? formatNumber(last) : `${formatNumber(first + 1)}-${formatNumber(last)}`)

// One no longer than can be scrolled through; the arrows go on to what is left out.
const cutToScroll = (range) => range && { ...range, size: Math.min(range.size, MOST) }
// One that ends with the last of `count` records; one that begins past them is the last record.
export function cutToEnd({ from, size }, count) {
  const start = Math.min(from, count - 1)
  return { from: start, size: Math.min(from + size, count) - start || 1 }
}

// How many records of its range a stretch has: all that were asked for, until it is known that there are fewer.
export const lengthWanted = (stretch) => (stretch.ids || !stretch.more ? lengthOf(stretch) : stretch.upTo - stretch.base)

// The range the view (search.js) keeps as a text, null without one. `isGrouped()`: whether the list has groups, whose records have no
// places of their own.
export const rangeIn = (view, isGrouped) => computed(() => (isGrouped() ? null : cutToScroll(readRange(view.range))))

// `view`: what the screen shows, `range` the one of it (rangeIn); `ask`: the view's (live.js); `show(stretch, start, found)`: puts the records on the screen, `found`
// being those from the place `start` on; `orderNow()`: the order they stand in.
export function useRange({ view, range, ask, model, names, show, orderNow }) {
  const known = new Map() // the record the range begins with where it is far down: found by its place once, and by itself after that
  let isTyped = false // the range was just typed, and not turned to

  const put = (next) => Object.assign(view, { range: next ? textOfRange(next) : '', offset: next ? next.from : 0, top: 0, end: false })

  // Takes the range typed, or gives null where the text names none; else whether it is longer than can be scrolled through. `count`:
  // how many records there are, null where that is not known.
  const choose = (text, count) => {
    const said = readRange(text)
    if (!said) {
      return null
    }
    isTyped = true
    const there = count ? cutToEnd(said, count) : said
    put(cutToScroll(there))
    return { isTooLong: there.size > MOST }
  }
  // The next as many records, or those before.
  const turn = (by) => {
    const { from, size } = range.value
    put({ from: Math.max(0, from + (by * size)), size })
  }

  const firstOf = async (domain, order, from) => {
    const asked = JSON.stringify([domain, order || '', from])
    if (!known.has(asked)) {
      // asked once: the record at a place; from it on the list is followed
      const { ids } = await api.model(model, 'search', { domain, order, offset: from, limit: 1 })
      known.clear()
      known.set(asked, ids[0] || 0)
    }
    return known.get(asked)
  }

  // The records of the range from where the person looks on: { start: the place of the first, records, more }. Those far down are found from the
  // first of them, so that what stands above is gone through once and not at every look.
  async function read(domain, order) {
    const { from, size } = range.value
    const body = { domain, fields: names, order }
    if (from > MOST) {
      const first = await firstOf(domain, order, from)
      const found = first ? await ask(model, 'search', { ...body, limit: Math.min(CHUNK, size), from: first }) : { records: [], more: false }
      return { ...found, start: from, first }
    }
    const line = Math.max(0, Math.min(view.offset - from, size - 1))
    const at = Math.max(0, line - (CHUNK / 4))
    return { ...(await ask(model, 'search', { ...body, limit: Math.min(CHUNK, size - at), offset: from + at })), start: from + at, first: 0 }
  }

  // The list has no record at these places: the range typed is cut to the end, one that was there before others deleted what it
  // held goes up to the last ones. False when there is no record at all.
  async function goUp(domain, isWanted) {
    const { from, size } = range.value
    const { count } = await ask(model, 'count', { domain })
    if (!isWanted()) {
      return true // other places were typed meanwhile, or something else is looked for
    }
    put(count > 0 ? cutToEnd({ from: isTyped ? from : Math.min(from, Math.max(0, count - size)), size }, count) : null)
    return count > 0
  }

  // review: it asks again while places and count disagree, which they do only as long as others add and delete at that very place
  // Shows the range; `isWanted()`: whether nothing else was asked meanwhile. False when there is nothing to show it of.
  async function load(domain, isWanted) {
    const order = orderNow()
    const { from, size } = range.value
    const { start, first, records, more } = await read(domain, order)
    if (!isWanted()) {
      return true
    }
    if (records.length > 0) {
      isTyped = false
      const stretch = newStretch({ domain, order, base: from, upTo: from + size, total: start + records.length, at: start - from, records, first: first || (start === from ? records[0].id : 0), more, before: from > 0 })
      show(stretch, start, { records, more })
      return true
    }
    if (first) {
      known.clear() // the record it began with is gone: counted to again
    } else if (start > from) {
      Object.assign(view, { offset: from })
    } else if (!(await goUp(domain, isWanted))) {
      return false
    }
    return isWanted() ? load(domain, isWanted) : true
  }

  return { choose, turn, load, leave: () => put(null) }
}

// What a person is told who asked for more than one can scroll through.
export const tooLongText = () => t('A list shows {0} records at a time. The arrows go on to the next ones.', formatNumber(MOST))
