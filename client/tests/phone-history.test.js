// Unit tests of Back over a form, with Vue Router's own histories: the second entry a sheet gives the first page of a tab, by
// which the form stays with what was typed in it, and the address that entry's page has by the time Back comes to it.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h, nextTick } from 'vue'

import { browserWindow } from './browser-window.js'
import { createApp, nodeOf, partOf } from './drawing.js'
import { inTurn } from '../src/shared/in-turn.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.document = { activeElement: null, querySelector: () => null, addEventListener() {}, removeEventListener() {} }
// A tab opened at an address: the globals a browser has, before anything asks for them.
function openTab(address) {
  globalThis.window = browserWindow(address)
  Object.defineProperty(globalThis, 'location', { configurable: true, value: globalThis.window.location })
  Object.defineProperty(globalThis, 'history', { configurable: true, value: globalThis.window.history })
  return globalThis.window
}
openTab('#/')

const { createMemoryHistory, createRouter, createWebHashHistory, RouterView, useRoute } = await import('vue-router')
const { api } = await import('../src/server/api.js')
const { handOverParts } = await import('../src/shared/own-parts.js')
const { loadViews } = await import('../src/shared/store.js')
const { followBack, followRouter, openSheet } = await import('../src/shared/sheets.js')
const { shownOf, trailOf } = await import('../src/shared/trail.js')
const parts = {
  FormNode: await partOf('../src/forms/FormNode.vue'),
  FieldWidget: await partOf('../src/fields/FieldWidget.vue'),
  X2manyList: await partOf('../src/fields/X2manyList.vue'),
  X2manyRow: await partOf('../src/fields/X2manyRow.vue'),
}
const FormView = await partOf('../src/forms/FormView.vue')

const ORDER = [{ name: 'name', label: 'Name', type: 'char' }, { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line', inverse: 'order_id' }]
const LINE = [{ name: 'order_id', label: 'Order', type: 'many2one', model: 'order' }, { name: 'unit', label: 'Unit', type: 'char' }]
const VIEWS = {
  order: { form: { id: 3, arch: '<form><field name="name"/><field name="line_ids"><list editable="bottom"><field name="unit"/></list></field></form>' } },
  line: { list: { id: 4, arch: '<list/>' } },
}

let app = null
afterEach(() => app?.unmount())

// Drawn components of a kind, in order.
function drawn(part, vnode = app._instance.subTree, found = []) {
  if (vnode?.component) {
    if (vnode.component.type === part) {
      found.push(vnode.component.setupState)
    }
    drawn(part, vnode.component.subTree, found)
  }
  if (Array.isArray(vnode?.children)) {
    vnode.children.forEach((child) => drawn(part, child, found))
  }
  return found
}

// The client at an address of the order 5 or a new one, over `history`: its form, the server's records and what was written.
async function openOrder(address, history) {
  const it = { orders: { 5: { name: 'Old', line_ids: [] } }, lines: {}, written: [] }
  const answers = {
    get_views: (model) => ({ fields: model === 'order' ? ORDER : LINE, may: { create: true, write: true, unlink: true }, views: VIEWS[model] }),
    default_get: () => ({ values: {} }),
    onchange: () => ({ value: {} }),
    new_id: () => ({}),
    read: (model, { ids }) => ({ records: ids.map((id) => ({ id, ...(model === 'order' ? it.orders : it.lines)[id] })) }),
    create(model, { values }) {
      it.orders[6] = { line_ids: [] }
      it.keep(6, values)
      return { id: 6 }
    },
    write(model, { ids, values }) {
      it.keep(ids[0], values)
      return {}
    },
  }
  it.keep = (id, { line_ids: commands = [], ...values }) => {
    it.written.push([id, { ...values, ...(commands.length ? { line_ids: structuredClone(commands) } : {}) }])
    Object.assign(it.orders[id], values)
    for (const [, , line] of commands) {
      const made = Object.keys(it.lines).length + 1
      it.lines[made] = line
      it.orders[id].line_ids.push(made)
    }
  }
  api.model = async (model, action, body) => structuredClone(answers[action](model, structuredClone(body)))
  const screens = await loadViews('order', [[3, 'form']])
  const action = { id: 6, defaults: {} }
  const Page = {
    setup() {
      const route = useRoute()
      return () => {
        const trail = trailOf(route)
        return h(FormView, { key: route.path + (route.query.w || ''), model: 'order', screens, recordId: shownOf(trail).id, trail, action, crumbs: [] })
      }
    },
  }
  const router = createRouter({ history, routes: [{ path: '/a/:action/:trail*', name: 'action', component: Page }] })
  followRouter(router, history)
  app = createApp({ render: () => h(RouterView) })
  app.config.globalProperties.t = (text) => text
  app.config.warnHandler = () => {}
  app.directive('focus', {})
  Object.entries(parts).forEach(([name, part]) => app.component(name, part))
  handOverParts(app, { FormNode: parts.FormNode })
  app.use(router)
  await router.push(address)
  app.mount(nodeOf({}))
  const view = () => drawn(FormView)[0]
  const ready = () => waitUntil(() => view()?.version && !view().form.busy, 'the form is there')
  await ready()
  return Object.assign(it, { router, view, ready })
}

// A line added in its sheet, which is put away again.
async function addLine(it, unit) {
  await waitUntil(() => drawn(parts.X2manyList)[0]?.state.ready, 'the lines are there')
  const release = openSheet(() => {})
  await drawn(parts.X2manyList)[0].add()
  it.view().form.lines.line_ids.at(-1).values.unit = unit
  release()
  await nextTick()
}

test('Back from a page to its own first entry keeps the form and what was typed: a line is saved once', async () => {
  const tab = openTab('#/a/6/5')
  followBack()
  const it = await openOrder('/a/6/5', createWebHashHistory())
  await addLine(it, 'kg')
  assert.deepEqual([tab.at, tab.entries.length], [1, 2], 'the sheet gave Back something to go from')
  const [before, updates] = [it.view(), []]
  it.router.afterEach((to) => updates.push(to.path))
  tab.history.go(-1)
  await waitUntil(() => updates.length === 1, 'the router has heard of it')
  assert.deepEqual([tab.at, tab.left, it.written], [0, false, []], 'nothing is saved: the form stays')
  assert.equal(it.view(), before)
  assert.equal(it.view().dirty, true)
  await it.view().save()
  await it.ready()
  assert.deepEqual(it.written, [[5, { line_ids: [[0, 0, { unit: 'kg' }]] }]])
  assert.equal(it.view().dirty, false)
  it.view().form.setValue('name', 'New')
  await it.view().save()
  assert.deepEqual(it.written.slice(1), [[5, { name: 'New' }]], 'and a second save writes only what is new')
  assert.equal(it.orders[5].line_ids.length, 1)
})

test('a record saved for the first time is what Back shows below the sheet\'s entry, and Back again leaves', async () => {
  const tab = openTab('#/a/6/new')
  followBack()
  const it = await openOrder('/a/6/new?m=9', createWebHashHistory())
  await addLine(it, 'kg')
  it.view().form.setValue('name', 'Made')
  await it.view().save()
  await waitUntil(() => tab.location.hash === '#/a/6/6?m=9', 'the address follows the record')
  await it.ready()
  await it.router.push('/a/6/5')
  await inTurn([[-1, 6], [1, 5], [-1, 6]], async ([by, record]) => {
    tab.history.go(by)
    await waitUntil(() => it.view()?.form.id === record && it.view().version && !it.view().form.busy, 'the way there and back is as ever')
  })
  const updates = []
  it.router.afterEach((to) => updates.push(to.fullPath))
  tab.history.go(-1)
  await waitUntil(() => updates.length === 1, 'the router has heard of it')
  await it.ready()
  assert.deepEqual([tab.at, tab.location.hash, updates], [0, '#/a/6/6?m=9', ['/a/6/6?m=9']])
  assert.equal(tab.history.state.position, 0, 'where the entry stands is kept')
  assert.deepEqual([it.view().form.id, it.view().form.values.name, it.written.length], [6, 'Made', 1])
  tab.history.go(-1)
  await waitUntil(() => tab.left, 'one more leaves')
  await it.router.push('/a/6/5') // and what is opened from there is an entry as any other, which Back leaves for the record
  await it.ready()
  tab.history.go(-1)
  await waitUntil(() => it.view()?.form.id === 6 && it.view().version, 'the record again')
  assert.equal(it.written.length, 1)
})

test('an update to the same address saves nothing; another screen saves first', async () => {
  openTab('#/')
  const history = createMemoryHistory()
  const it = await openOrder('/a/6/5', history)
  await addLine(it, 'kg')
  history.push(history.location)
  const updates = []
  it.router.afterEach((to) => updates.push(to.path))
  it.router.back()
  await waitUntil(() => updates.length === 1, 'the router has heard of it')
  assert.deepEqual([it.written, it.view().dirty], [[], true])
  await it.router.push({ path: '/a/6/5', query: { w: '{"name":"Other"}' } })
  assert.equal(it.written.length, 1, 'an action changed by its address is another screen')
  await it.ready()
  it.view().form.setValue('name', 'New')
  await it.router.push({ path: '/a/6/new', query: { w: '{"name":"Other"}' } })
  assert.deepEqual(it.written, [[5, { line_ids: [[0, 0, { unit: 'kg' }]] }], [5, { name: 'New' }]])
})
