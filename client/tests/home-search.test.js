// Unit tests of the Home screen's search: the Search button that only touch shows opens the same
// focused box that typing a letter starts, and typing still opens it without the button.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { nextTick } from 'vue'
import { createApp } from './drawing.js'
import { loadComponent, moduleOf, sourceOf } from './component.js'

const componentFile = new URL('../src/app/HomeScreen.vue', import.meta.url)

globalThis.__home = {
  router: { push() {} },
  session: { user: { is_admin: false, settings: null } },
  menus: [{ id: 1, name: 'Sales' }],
}

const Home = await loadComponent(componentFile, {
  'vue-router': moduleOf('export function useRouter() { return globalThis.__home.router }'),
  '../server/api.js': moduleOf('export const session = globalThis.__home.session'),
  '../shared/actions.js': moduleOf('export function followMenu(deed) { globalThis.__home.followed = deed }'),
  '../shared/motion.js': moduleOf('export function staggerOf(at) { return at }'),
  '../shared/store.js': moduleOf(`
    export const state = { get menus() { return globalThis.__home.menus } }
    export function menuRoute(menu) { return menu.action ? null : { name: 'app-' + menu.id } }
    export function firstDeed(menu) { return menu.action || null }
  `),
  '../shared/texts.js': moduleOf('export function t(text) { return text }'),
  './apps.svg': moduleOf('export default "apps.svg"'),
  './HomeBackground.vue': moduleOf('export default {}'),
  './HomeLook.vue': moduleOf('export default {}'),
})


async function openHome() {
  const listeners = new Map()
  globalThis.window = {
    addEventListener(type, run) {
      listeners.set(type, run)
    },
    removeEventListener(type, run) {
      if (listeners.get(type) === run) {
        listeners.delete(type)
      }
    },
  }
  globalThis.__home.menus = [{ id: 1, name: 'Sales' }]
  globalThis.__home.session.user = { is_admin: false, settings: null }
  const app = createApp({ ...Home, render: () => null })
  app.mount({})
  return { app, state: app._instance.setupState, listeners }
}

const textBox = () => ({
  focused: false,
  selection: null,
  focus() {
    this.focused = true
  },
  setSelectionRange(at) {
    this.selection = at
  },
})

test('the Search button opens an empty focused search and keeps what is typed if it is already open', async () => {
  const { app, state } = await openHome()
  try {
    const box = textBox()
    state.searchBox = box
    assert.equal(state.searching, false)
    state.openSearch()
    assert.equal(state.searching, true)
    assert.equal(state.typed, '')
    await nextTick()
    assert.equal(box.focused, true)
    assert.equal(box.selection, 0)
    state.typed = 'sal'
    box.focused = false
    state.openSearch()
    await nextTick()
    assert.equal(state.typed, 'sal')
    assert.equal(box.focused, true)
    state.stopSearch()
    assert.equal(state.searching, false)
    assert.equal(state.typed, '')
  } finally {
    app.unmount()
  }
})

test('typing a letter on a computer still opens the focused search without the button', async () => {
  const { app, state, listeners } = await openHome()
  try {
    const box = textBox()
    state.searchBox = box
    const keydown = listeners.get('keydown')
    assert.equal(typeof keydown, 'function')
    let prevented = false
    keydown({
      key: 's',
      target: { closest: () => null },
      ctrlKey: false,
      metaKey: false,
      altKey: false,
      preventDefault: () => {
        prevented = true
      },
    })
    assert.equal(prevented, true)
    assert.equal(state.searching, true)
    assert.equal(state.typed, 's')
    await nextTick()
    assert.equal(box.focused, true)
    assert.equal(box.selection, 1)
  } finally {
    app.unmount()
  }
})

test('an app that lists no records has a tile too, which does what its menu does', async () => {
  const { app, state } = await openHome()
  const deed = { model: 'ir.actions.act_url', url: '/site' }
  try {
    globalThis.__home.menus = [{ id: 2, name: 'Website', action: deed }, { id: 3, name: 'Empty', action: null }]
    globalThis.__home.session.user = { is_admin: false, settings: null, again: true }
    await nextTick()
    assert.deepEqual(state.all.map((one) => [one.menu.name, one.deed]), [['Website', deed], ['Empty', null]])
    state.openFirst()
    assert.equal(globalThis.__home.followed, deed)
  } finally {
    app.unmount()
  }
})

test('the Search button calls openSearch and touch is the only thing that shows it', () => {
  const view = sourceOf(componentFile)
  assert.match(view, /<button class="home-search-button" type="button" :aria-label="t\('Search\.\.\.'\)" @click="openSearch">/u)
  assert.match(view, /\{\{ t\('Search'\) \}\}/u)
  assert.ok(view.indexOf('class="home-search-button"') < view.indexOf('class="home-grid"'), 'the button sits beside the app tiles')
  const bar = readFileSync(new URL('../src/app/bar.css', import.meta.url), 'utf8')
  assert.match(bar, /\.home-search-button \{\s*display: none;\s*\}/u)
  const phone = readFileSync(new URL('../src/styles/touch.css', import.meta.url), 'utf8')
  assert.match(phone, /:root\.is-touch \.home-search-button \{\s*display: flex;[\s\S]*?min-height: 44px;/u)
})

test('an administrator sees the Apps tile after the apps of the menus, and nobody else sees it', async () => {
  const tiles = async (isAdmin) => {
    const { app, state } = await openHome()
    globalThis.__home.session.user = { is_admin: isAdmin, settings: null }
    await nextTick()
    const names = state.all.map((one) => one.menu.name)
    app.unmount()
    return names
  }
  assert.deepEqual(await tiles(true), ['Sales', 'Apps'])
  assert.deepEqual(await tiles(false), ['Sales'])
})
