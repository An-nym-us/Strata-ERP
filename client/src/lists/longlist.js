// Lists of any length on one screen: which records of a search are held in the browser, and which lines of
// the table are drawn. A search is read a chunk at a time, where the person looks; its records are found
// again by their ids, asked for once, so that the order stands still while one scrolls and is worked out once.
import { markRaw, reactive } from 'vue'

import { api } from '../server/api.js'

export const CHUNK = 80 // records read at a time
export const MOST = 100000 // lines one can scroll through; the arrows go on to the ones after them
const KEPT = 4000 // records held of one search: those farthest from where one looks go first

// The records one search finds, from the one at `base` on. `total`: how many it finds in all, as far as is
// known; `loaded`: the records held, by their place after `base`; `ids`: those of all, once they were asked for.
// `first`: the id of the record at `base`, when the stretch was found from a record and not by counting to it (243).
// `positioned` says whether `base` is its true place in the search (not when it was found from the end without
// a whole count: `base` is then only its own window's start). `ends` says its last line is the search's last
// record, `more` that records follow the window, `before` that records stand before it.
// `upTo`: the place it ends before, where only a part of the search is shown (ranges.js).
export function newStretch({ domain, order, base = 0, total = 0, at = 0, records = [], first = 0, positioned = true, ends = false, more = false, before = false, upTo = Infinity }) {
  return reactive({ domain: markRaw(domain), order, base, total, first, more, ends, before, positioned, upTo, loaded: new Map(records.map((record, index) => [at + index, record])), ids: null, asking: markRaw({ ids: null, chunks: new Set() }) })
}

export const lengthOf = (stretch) => Math.min(Math.max(0, Math.min(stretch.total, stretch.upTo) - stretch.base), MOST)

// `ask` is the view's (live.js): the records it reads are followed.
export function stretchReader(ask, model, names) {
  // The ids of all its records. How many there are is then known too, as far as one can scroll.
  const readIds = (stretch) => {
    stretch.asking.ids ||= (async () => {
      const whereFrom = { domain: stretch.domain, limit: Math.min(MOST, stretch.upTo - stretch.base), order: stretch.order }
      // asked once: the order stands still while one scrolls
      let found = stretch.first ? await api.model(model, 'search', { ...whereFrom, from: stretch.first }) : null
      if (!found || found.ids.length === 0) { // the first record is gone: counted to, as far down as it stood
        // Past what one can scroll, or from a place not counted, there is no offset to fall back on, unless the person asked by the place.
        found = stretch.positioned && (stretch.base <= MOST || stretch.upTo < Infinity)
          ? await api.model(model, 'search', { ...whereFrom, offset: stretch.base }) // asked once: as above
          : { ids: [], more: false }
      }
      const { ids, more } = found
      for (const [at, record] of stretch.loaded) {
        if (record.id !== ids[at]) {
          stretch.loaded.delete(at) // others came or went since it was read
        }
      }
      stretch.ids = markRaw(ids)
      stretch.more = more
      stretch.ends = !more
      stretch.total = more ? Math.max(stretch.total, stretch.base + ids.length) : stretch.base + ids.length
      return ids
    })().catch((problem) => {
      stretch.asking.ids = null // the next look asks again
      throw problem
    })
    return stretch.asking.ids
  }

  const letGo = (stretch, middle) => {
    if (stretch.loaded.size > KEPT) {
      for (const at of [...stretch.loaded.keys()]) {
        if (Math.abs(at - middle) > KEPT / 2) {
          stretch.loaded.delete(at)
        }
      }
    }
  }

  // Reads the records from `from` up to `to` that are not held, whole chunks at a time.
  async function need(stretch, from, to) {
    const ids = await readIds(stretch)
    const chunks = []
    for (let chunk = Math.floor(from / CHUNK); chunk * CHUNK < Math.min(to, ids.length); chunk += 1) {
      const places = Array.from({ length: Math.min(CHUNK, ids.length - (chunk * CHUNK)) }, (_, index) => (chunk * CHUNK) + index)
      if (!stretch.asking.chunks.has(chunk) && places.some((at) => !stretch.loaded.has(at))) {
        chunks.push({ chunk, places })
      }
    }
    await Promise.all(chunks.map(async ({ chunk, places }) => {
      stretch.asking.chunks.add(chunk)
      try {
        const { records } = await ask(model, 'search', { domain: [['id', 'in', places.map((at) => ids[at])]], fields: names, limit: CHUNK, active_test: false })
        const found = new Map(records.map((record) => [record.id, record]))
        places.forEach((at) => stretch.loaded.set(at, found.get(ids[at]) || { id: ids[at], gone: true }))
      } finally {
        stretch.asking.chunks.delete(chunk)
      }
    }))
    letGo(stretch, (from + to) / 2)
  }

  return { readIds, need }
}

// The records held, in their order, with `undefined` where some are missing between two of them.
export function recordsHeld(stretch) {
  const out = []
  let last = null
  for (const at of [...stretch.loaded.keys()].sort((one, other) => one - other)) {
    if (last !== null && at > last + 1) {
      out.push(undefined)
    }
    out.push(stretch.loaded.get(at))
    last = at
  }
  return out
}

// How many lines a part of the table takes: a group has one of its own, and one at its end when it is
// longer than can be scrolled through. `part`: { group (null when nothing is grouped), stretch (null when closed) }, or
// { rest }, the one line that stands for more groups than were read (listgroups.js).
const tooLong = (part) => Boolean(part.group && part.stretch && part.stretch.total > MOST)
const linesOf = (part) => (part.group || part.rest ? 1 : 0) + (part.stretch ? lengthOf(part.stretch) : 0) + (tooLong(part) ? 1 : 0)
export const lineCount = (parts) => parts.reduce((sum, part) => sum + linesOf(part), 0)

// The lines from `from` up to `to`: { kind: 'group' | 'record' | 'more' | 'rest', key, part, at, record }. A record
// that is not held yet has none: its line is drawn empty until it is.
export function linesBetween(parts, from, to) {
  const out = []
  let start = 0
  parts.forEach((part, index) => {
    const size = linesOf(part)
    const heads = part.group ? 1 : 0
    for (let line = Math.max(from - start, 0); line < Math.min(to - start, size); line += 1) {
      const at = line - heads
      if (part.rest) {
        out.push({ kind: 'rest', key: `g${index}rest`, part })
      } else if (at < 0) {
        out.push({ kind: 'group', key: `g${index}`, part })
      } else if (at >= lengthOf(part.stretch)) {
        out.push({ kind: 'more', key: `g${index}m`, part })
      } else {
        const record = part.stretch.loaded.get(at)
        out.push({ kind: 'record', key: record ? `g${index}r${record.id}` : `g${index}at${at}`, part, at, record })
      }
    }
    start += size
  })
  return out
}

// What of each part is drawn and not held: { stretch, from, to }.
export function missingAmong(lines) {
  const found = new Map()
  for (const { kind, part, at, record } of lines) {
    if (kind === 'record' && !record) {
      const one = found.get(part.stretch) || { stretch: part.stretch, from: at, to: at }
      found.set(part.stretch, { stretch: part.stretch, from: Math.min(one.from, at), to: Math.max(one.to, at + 1) })
    }
  }
  return [...found.values()]
}
