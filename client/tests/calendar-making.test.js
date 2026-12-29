// Unit tests of the quick box of a calendar: what is handed on when "More..." opens the whole form.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { loadComponent, moduleOf } from './component.js'
import { createApp, opened } from './drawing.js'
import { rememberValues } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { addEventListener() {}, removeEventListener() {} })

const file = new URL('../src/calendar/times.js', import.meta.url)
const stubs = {
  '../search/search.js': moduleOf('export const useSearch = () => globalThis.__times.search'),
  '../shared/store.js': moduleOf('export const attempt = async () => undefined; export const offerUndo = () => {}; export const sure = async () => true; export const tintOf = () => 0'),
  '../server/api.js': moduleOf('export const api = {}; export const session = { user: null, lang: "" }'),
}
const code = readFileSync(file, 'utf8').replace(/from '([^']+)'/gu, (whole, spec) => `from '${stubs[spec] || (spec === 'vue' ? import.meta.resolve('vue') : new URL(spec, file).href)}'`)
const { useTimes } = await import(moduleOf(code))
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  start: { name: 'start', label: 'Start', type: 'date' },
}

const props = (arch = {}) => ({ screens: { fields, may: { create: true, write: true, unlink: true }, ...arch }, action: { res_model: 'm', context: {}, names: {} } })
// What stands in for the search, and what the view said of when its records are read again.
function pretendedSearch(more = {}) {
  const followed = []
  return { followed, search: { view: {}, grouping: { value: null }, follow: (...args) => followed.push(args), live: { begin() {}, follow() {} }, domain: () => [], ...more } }
}

test('the quick box hands on what was typed as typed, and nothing as typed when nothing was', (own) => {
  const handedOn = []
  globalThis.__times = pretendedSearch({ openNew: (...args) => handedOn.push(args) })
  let times
  const app = createApp({
    setup() {
      times = useTimes(props(), parseXml('<calendar date_start="start" quick_create="1"><field name="name"/></calendar>'), { first: 1, scales: ['month'], points: true, grouped: () => ({ by: 'day', rows: '' }) })
      return () => null
    },
  })
  app.mount({})
  own.after(() => app.unmount())
  const [[reads, { busy }]] = globalThis.__times.followed
  assert.deepEqual([reads, busy()], [times.load, false], 'the records are read again when somebody saves one')
  times.data.making = { values: { start: '2026-12-22' }, name: '' }
  assert.equal(busy(), true, 'but not while a new one is being named')
  times.makeWhole()
  times.data.making.name = 'Meeting with Bob'
  times.makeWhole()
  assert.deepEqual(handedOn, [[{ start: '2026-12-22' }], [{ start: '2026-12-22', name: 'Meeting with Bob' }, ['name']]])
})

test('the records of a chart are not read again while one of its bars is held', async (own) => {
  let isHeld = true
  globalThis.__times = { ...pretendedSearch(), useTimes, moves: { drag: {}, moving: new Map(), busy: () => isHeld } }
  const putBack = rememberValues(globalThis, 'document', 'ResizeObserver')
  globalThis.document = { documentElement: { classList: { add() {}, remove() {} } } }
  globalThis.ResizeObserver = function ResizeObserver() {
    return { observe() {}, disconnect() {} }
  }
  const GanttView = await loadComponent(new URL('../src/calendar/GanttView.vue', import.meta.url), {
    './times.js': moduleOf('export const useTimes = (...args) => globalThis.__times.useTimes(...args)'),
    './bar-moves.js': moduleOf('export const useBarMoves = () => globalThis.__times.moves'),
  })
  const { close } = opened(GanttView, props({ gantt: parseXml('<gantt date_start="start" date_stop="start"/>') }))
  own.after(() => {
    close()
    putBack()
  })
  const [[, { busy }]] = globalThis.__times.followed
  assert.equal(busy(), true)
  isHeld = false
  assert.equal(busy(), false)
})
