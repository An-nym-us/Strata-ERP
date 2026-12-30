// Unit tests of the bar's menu on a narrow window: as many entries as there is room for, the others behind "More", and all of
// them again once there is room.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, nextTick, ref, shallowRef, watch } from 'vue'

import { createApp, partOf } from './drawing.js'
import { sourceOf } from './component.js'
import { nextTurn } from './waiting.js'

// What the browser tells of widths and of children: each watcher, what it watches, and how a test has it tell.
const watchers = { sizes: new Set(), parts: new Set() }
const watcherOf = (kind) => class {
  constructor(tell) {
    this.tell = tell
    this.seen = []
    watchers[kind].add(this)
  }

  observe(node) {
    this.seen.push(node)
  }

  disconnect() {
    this.seen = []
  }
}
globalThis.ResizeObserver = watcherOf('sizes')
globalThis.MutationObserver = watcherOf('parts')
globalThis.document = { activeElement: null }
const { useFitting } = await import('../src/app/fitting.js')

const part = (width, look) => ({ width: ref(width), matches: (asked) => asked.split(', ').includes(look) })

// A bar of `room` pixels: 100 for what always stands in it, and 50 for each entry, or for "More" once one is behind it.
async function barOf(entries, room) {
  const it = { entries: ref(Array(entries).fill({})), room: ref(room), parts: [part(0, '.bar-menu'), part(0, '.bar-space'), part(100, '.bar-user')] }
  const wide = () => it.parts.reduce((sum, one) => sum + one.width.value, 0) + (50 * it.shown.value) + (it.shown.value < it.entries.value.length ? 50 : 0)
  it.more = { contains: (one) => one === 'in More' } // "More", there while an entry is behind it
  it.bar = {
    querySelector: () => (it.shown.value < it.entries.value.length ? it.more : null),
    addEventListener: (type, run) => (it[type] = run),
    get children() {
      return it.parts
    },
    get clientWidth() {
      return it.room.value
    },
    get scrollWidth() {
      return Math.max(it.room.value, wide())
    },
  }
  const bar = shallowRef(null)
  const before = { sizes: watchers.sizes.size, parts: watchers.parts.size }
  it.app = createApp({ setup() {
    it.shown = useFitting(bar, () => it.entries.value)
    return () => null
  } })
  it.app.mount({})
  bar.value = it.bar // as it comes once somebody is logged in
  await nextTurn()
  ;[it.sizes] = [...watchers.sizes].slice(before.sizes)
  ;[it.children] = [...watchers.parts].slice(before.parts)
  return it
}

test('all entries stand in a bar that has room, and one pixel too few puts two behind More, which takes room itself', async () => {
  assert.equal((await barOf(4, 300)).shown.value, 4)
  assert.equal((await barOf(4, 299)).shown.value, 2)
})

test('a bar with no room for a single entry ends with none, and one without entries is left alone', async () => {
  assert.equal((await barOf(4, 90)).shown.value, 0)
  assert.equal((await barOf(0, 90)).shown.value, 0)
})

test('it is worked out again when the window, the app or anything beside the menu changes, and nothing is watched once the bar is gone', async () => {
  const one = await barOf(4, 299)
  assert.deepEqual(one.sizes.seen, [one.bar, one.parts[2]], 'the bar and what stands beside the menu; not the menu, which gives way')
  one.room.value = 300
  one.sizes.tell()
  await nextTurn()
  assert.equal(one.shown.value, 4, 'the entries come back with the room')
  one.parts[2].width.value = 101 // a company is ticked
  one.sizes.tell()
  await nextTurn()
  assert.equal(one.shown.value, 2)
  one.parts[2].width.value = 100
  const jobs = part(40, '.bar-jobs')
  one.parts.push(jobs) // a job begins
  one.children.tell()
  await nextTurn()
  assert.equal(one.shown.value, 2)
  assert.ok(one.sizes.seen.includes(jobs), 'what came later is watched as well')
  one.parts.pop()
  one.children.tell()
  await nextTurn()
  assert.equal(one.shown.value, 4, 'and its room is given back')
  one.entries.value = Array(9).fill({})
  await nextTick()
  await nextTurn()
  assert.equal(one.shown.value, 3)
  one.app.unmount()
  assert.deepEqual([one.sizes.seen, one.children.seen], [[], []])
})

test('while somebody is in More it stays, and gives way further; once they have left it all is worked out anew', async () => {
  const one = await barOf(6, 300)
  assert.equal(one.shown.value, 3)
  const seen = []
  one.app.runWithContext(() => watch(one.shown, (count) => seen.push(count), { flush: 'sync' }))
  globalThis.document.activeElement = 'in More'
  one.parts[2].width.value = 130 // a job begins
  one.sizes.tell()
  await nextTurn()
  assert.deepEqual([one.shown.value, seen], [2, [2]], 'all six were never shown, which would take More away')
  one.parts[2].width.value = 100
  one.sizes.tell()
  await nextTurn()
  globalThis.document.activeElement = null // while the focus moves nothing has it
  one.focusout({ relatedTarget: 'in More' })
  await nextTurn()
  assert.equal(one.shown.value, 2, 'from one entry of More to another')
  one.focusout({ relatedTarget: 'elsewhere' })
  await nextTurn()
  assert.equal(one.shown.value, 3)
  const before = [...seen]
  one.focusout({ relatedTarget: 'elsewhere' })
  await nextTurn()
  assert.deepEqual(seen, before, 'what moves elsewhere in the bar is not its business')
  one.app.unmount()
})

test('what has no room is under More, titles over entries with others under them, by the same list as a phone has', () => {
  const app = sourceOf(new URL('../src/app/App.vue', import.meta.url))
  assert.match(app, /<bar-drop v-if="fitting < entries\.length" class="bar-more">[\s\S]*<menu-list :menus="entries\.slice\(fitting\)"/u)
  assert.match(app, /class="app-menu sheet-menu"[^\n]*<menu-list :menus="root\.children"/u)
})

test('the bar\'s own words stay on one line, and what opens from it is not told to', () => {
  const css = readFileSync(new URL('../src/app/bar.css', import.meta.url), 'utf8')
  assert.match(css, /\.bar-menu > \* \{\s*flex: none;\s*white-space: nowrap;/u)
  assert.match(css, /\.bar-drop-list \{[^}]*white-space: normal;/u)
})

test('an entry opens what the menu says now, also after the settings changed it', async () => {
  Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
  const MenuEntry = await partOf('../src/app/MenuEntry.vue')
  const entry = (action) => ({ id: 4, name: 'Orders', children: [], action })
  const menu = ref(entry({ id: 7, model: 'ir.actions.act_window' }))
  const app = createApp({ render: () => h(MenuEntry, { menu: menu.value, root: { id: 1 } }) })
  app.component('RouterLink', () => null)
  app.mount({})
  const { setupState } = app._instance.subTree.component
  assert.deepEqual([setupState.target.params, setupState.doesSomething], [{ action: 7 }, false])
  menu.value = entry({ id: 8, model: 'ir.actions.act_window' })
  await nextTick()
  assert.deepEqual([setupState.target.params, setupState.doesSomething], [{ action: 8 }, false])
  menu.value = entry({ id: 9, model: 'ir.actions.act_url' })
  await nextTick()
  assert.equal(setupState.doesSomething, true)
  app.unmount()
})
