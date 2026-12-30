// Tests the way from a screen into Studio and back (apps/studio/editor/src/open.js, way-back.js): the button opens the very screen
// that was looked at, the menu entry of an app that app's own side, and leaving goes back to it, to nowhere else and only once. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-open.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { RUNNING_ADDRESSES } from '../../client/tests/running-addresses.js'

const kept = new Map()
const went = []
Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, value: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, String(value)), removeItem: (key) => kept.delete(key) } })
Object.defineProperty(globalThis, 'location', { configurable: true, value: { pathname: '/web', replace: (address) => went.push(address) } })

const { addressOf, mount } = await import('../../apps/studio/editor/src/open.js')
const { forgetPlace, placeBefore } = await import('../../apps/studio/editor/src/way-back.js')

beforeEach(() => {
  kept.clear()
  went.length = 0
})

test('the button opens the screen that was looked at', () => {
  assert.equal(addressOf({ actionId: 47, viewType: 'form' }), '#/screens/47')
  assert.equal(addressOf({ actionId: '47', viewType: 'kanban' }), '#/screens/47.kanban')
  assert.equal(addressOf({ actionId: 47, viewType: 'activity' }), '#/screens/47', 'one Studio does not arrange: the form of the same menu')
})

test('without an action to go by, Studio asks which screen', () => {
  assert.deepEqual([null, {}, { actionId: 0, viewType: 'list' }, { actionId: 'sale.order', viewType: 'list' }, { actionId: -1 }].map(addressOf), Array(5).fill('#/screens'))
})

test('leaving goes back to where Studio was opened from, once', () => {
  mount(null, { tag: 'studio.edit', seen: { actionId: 47, viewType: 'list' }, from: '#/a/47/12?m=3' })
  assert.deepEqual(went, ['/studio#/screens/47.list'])
  assert.equal(placeBefore(), '/web#/a/47/12?m=3')
  assert.equal(placeBefore(), '/')
})

test('the menu entry of an app opens its own side, and leaving goes back to where one was', () => {
  mount(null, { tag: 'website.edit', seen: { actionId: 47, viewType: 'list' }, from: '#/a/47?m=3' })
  assert.deepEqual(went, ['/studio#/website'], 'not the screen that was looked at')
  assert.equal(placeBefore(), '/web#/a/47?m=3')
})

test('a tag that names no side opens Studio itself, and no address of its own', () => {
  for (const tag of [undefined, '', 'website', 'website.edited', 'my.website.edit', 'Website.edit', '../x.edit', '//example.org/.edit', 'a/b.edit', 'a b.edit', 'website.edit\n']) {
    mount(null, { tag, seen: null, from: '#/a/47' })
  }
  assert.deepEqual([...new Set(went)], ['/studio#/'])
})

test('from a menu, leaving goes home, also after a visit that was not left by its button', () => {
  mount(null, { tag: 'studio.edit', seen: null, from: '#/a/47' })
  forgetPlace()
  assert.equal(placeBefore(), '/')
})

test('no other address is ever gone to', () => {
  for (const from of [undefined, '', 'https://example.org/#/a', '//example.org/#/', ...RUNNING_ADDRESSES]) {
    mount(null, { tag: 'studio.edit', seen: null, from })
    assert.equal(placeBefore(), '/')
  }
  for (const bad of ['//example.org/#/', '/\\example.org/#/', 'https://example.org/#/', '/web']) {
    kept.set('studio.from', bad)
    assert.equal(placeBefore(), '/')
  }
})
