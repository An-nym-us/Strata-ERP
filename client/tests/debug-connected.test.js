// Tests of debug mode connected: the entries each kind of person sees, the switch's address and
// leaving, the one module that asks the debug server, a refusal, the panels' answer shapes, and
// that every screen with a model describes itself to the bug menu.
import assert from 'node:assert/strict'
import { readdirSync } from 'node:fs'
import { test } from 'node:test'
import { effectScope, nextTick } from 'vue'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'
import { settlePromises } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { applyDebugAddress, debugAddress, debugMode, leaveDebugMode } = await import('../src/debug/debug-mode.js')
const { bugEntries, groupEntries } = await import('../src/debug/debug-menu.js')
const { bugScreen, recordOnScreen, useDebugScreen } = await import('../src/debug/debug-screen.js')
const { debugRecord, debugScreen } = await import('../src/debug/debug-api.js')
const { recordFacts } = await import('../src/debug/record-facts.js')
const panels = await import('../src/debug/debug-panels.js')

// A storage that keeps its values for as long as the object lives, as sessionStorage does for a tab.
function memoryStorage() {
  const kept = new Map()
  return {
    getItem: (key) => (kept.has(key) ? kept.get(key) : null),
    setItem: (key, value) => kept.set(key, String(value)),
  }
}

function useStorage(storage) {
  Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, value: storage })
}

// Runs `run` with the named globals replaced (undefined deletes them), then puts back what was there.
async function withGlobals(values, run) {
  const before = Object.fromEntries(Object.keys(values).map((key) => [key, Object.hasOwn(globalThis, key) ? globalThis[key] : undefined]))
  for (const [key, value] of Object.entries(values)) {
    if (value === undefined) {
      delete globalThis[key]
    } else {
      globalThis[key] = value
    }
  }
  try {
    return await run()
  } finally {
    for (const [key, value] of Object.entries(before)) {
      if (value === undefined) {
        delete globalThis[key]
      } else {
        globalThis[key] = value
      }
    }
  }
}

// A fake answer of fetch: `ok` as a real Response, `status`, and JSON only when there is a body.
function reply(status, body) {
  return {
    status,
    ok: status >= 200 && status < 300,
    json: async () => {
      if (body === undefined) {
        throw new Error('no JSON')
      }
      return body
    },
  }
}

test('the bug menu shows view entries to everyone, technical ones only to people in Settings, and leaves last', () => {
  assert.deepEqual(bugEntries({ on: false, model: 'res.partner', viewType: 'form', record: { id: 1 }, isAdmin: true }), [])
  const other = bugEntries({ model: 'res.partner', viewType: 'list', isAdmin: false })
  assert.deepEqual(other, [
    { key: 'fields', label: 'View fields', part: 'View' },
    { key: 'leave', label: 'Leave debug mode', part: '' },
  ])
  const otherForm = bugEntries({ model: 'res.partner', viewType: 'form', record: { id: 1 }, isAdmin: false })
  assert.deepEqual(otherForm.map((entry) => entry.key), ['fields', 'record', 'leave'])
  assert.deepEqual(otherForm.map((entry) => entry.part), ['View', 'View', ''])
  assert.deepEqual(otherForm.find((entry) => entry.key === 'record').label, 'Record data')
  // A new, unsaved record has no facts from the server yet: no Record data.
  assert.deepEqual(bugEntries({ model: 'res.partner', viewType: 'form', record: null, isAdmin: false }).map((entry) => entry.key), ['fields', 'leave'])
  // Nothing on a screen without a model but leaving debug mode.
  assert.deepEqual(bugEntries({ model: '', isAdmin: true }).map((entry) => entry.key), ['leave'])

  const admin = bugEntries({ model: 'res.partner', viewType: 'form', actionId: 6, record: { id: 1 }, isAdmin: true })
  assert.deepEqual(admin.map((entry) => entry.key), ['fields', 'record', 'view', 'edit', 'combined', 'inherited', 'search', 'action', 'access', 'rules', 'changes', 'leave'])
  assert.deepEqual(
    admin.filter((entry) => entry.part === 'Technical').map((entry) => entry.label),
    ['View: form', 'Change this view', 'Finished view', 'Which app changed what', 'Search view', 'Action', 'Access rights', 'Record rules', 'See the screens as the apps have them'],
  )
  assert.equal(admin.at(-1).key, 'leave')
  assert.deepEqual(groupEntries(admin).map((group) => [group.part, group.entries.map((entry) => entry.key)]), [
    ['View', ['fields', 'record']],
    ['Technical', ['view', 'edit', 'combined', 'inherited', 'search', 'action', 'access', 'rules', 'changes']],
    ['', ['leave']],
  ])
  // A list has no single record; without an action there is no Action entry; another view names its type.
  const listAdmin = bugEntries({ model: 'res.partner', viewType: 'list', actionId: 0, isAdmin: true })
  assert.equal(listAdmin.some((entry) => entry.key === 'record'), false)
  assert.equal(listAdmin.some((entry) => entry.key === 'action'), false)
  assert.equal(listAdmin.some((entry) => entry.key === 'editsearch'), true) // a form has no search
  assert.equal(bugEntries({ model: 'res.partner', viewType: 'list', isAdmin: true, changes: false }).find((entry) => entry.key === 'changes').label, 'See the screens as changed here')
  assert.equal(bugEntries({ model: 'res.partner', viewType: 'kanban', isAdmin: true }).find((entry) => entry.key === 'view').label, 'View: kanban')
  assert.deepEqual(bugEntries(), [{ key: 'leave', label: 'Leave debug mode', part: '' }])
})

test('the switch address says debug=1 or 0 before the hash and leave turns it off for the tab', async () => {
  useStorage(memoryStorage())
  await withGlobals(
    {
      location: { search: '?m=2', hash: '#/a/6?app=sale' },
      history: { state: { z: 1 }, replaceState() {} },
    },
    () => {
      debugMode.on = false
      assert.equal(debugAddress(true), '?m=2&debug=1#/a/6?app=sale')
      assert.equal(debugAddress(false), '?m=2&debug=0#/a/6?app=sale')
      // A debug word in the hash's query goes, so the page's own says on or off and the screen keeps its place.
      globalThis.location = { search: '?debug=1', hash: '#/a/6?m=2&debug=1' }
      assert.equal(debugAddress(false), '?debug=0#/a/6?m=2')
      assert.equal(debugAddress(true), '?debug=1#/a/6?m=2')
      globalThis.location = { search: '', hash: '#/a/6?debug=1' }
      assert.equal(debugAddress(false), '?debug=0#/a/6')
      assert.equal(debugAddress(true), '?debug=1#/a/6')

      // Leaving: off now, remembered as off for the tab, and the address a reload finds says off.
      assert.equal(applyDebugAddress('?debug=1', '#/a/6?m=2'), true)
      assert.equal(globalThis.sessionStorage.getItem('strata.debug'), '1')
      const replaced = []
      globalThis.location = { search: '?debug=1', hash: '#/a/6?m=2' }
      globalThis.history = { state: { z: 1 }, replaceState: (state, title, url) => replaced.push([state, title, url]) }
      leaveDebugMode()
      assert.equal(debugMode.on, false)
      assert.equal(globalThis.sessionStorage.getItem('strata.debug'), '0')
      assert.deepEqual(replaced, [[{ z: 1 }, '', '?debug=0#/a/6?m=2']])
      assert.equal(applyDebugAddress('', '#/a/6'), false) // another screen of the same tab stays off
      assert.equal(applyDebugAddress('', '#/a/6?debug=1'), true) // an address that asks for it still turns it on
      // Leaving with no address or history around still turns the flag off.
      leaveDebugMode()
      assert.equal(debugMode.on, false)
      assert.equal(applyDebugAddress('?debug=1', '#/a/6'), true)
    },
  )
  await withGlobals({ location: undefined, history: undefined, window: undefined }, () => {
    debugMode.on = true
    leaveDebugMode()
    assert.equal(debugMode.on, false)
    assert.equal(debugAddress(true), '?debug=1')
  })
})

test('debug-api posts the two debug questions as JSON, leaving absent ids out', async () => {
  const calls = []
  await withGlobals(
    {
      fetch: async (url, options) => {
        calls.push([url, options])
        return reply(200, { view: { id: 1 }, search: null })
      },
    },
    async () => {
      assert.deepEqual(await debugScreen({ model: 'sale.order', viewType: 'form', viewId: 12, actionId: 7 }), { view: { id: 1 }, search: null })
      await debugScreen({ model: 'sale.order', viewType: 'list' })
      await debugScreen({ model: 'res.partner', viewType: 'form', viewId: 0, actionId: 0 })
      await debugRecord({ model: 'res.partner', id: 42 })
    },
  )
  assert.deepEqual(calls.map((call) => [call[0], call[1].method, JSON.parse(call[1].body)]), [
    ['/api/debug/screen', 'POST', { model: 'sale.order', view_type: 'form', view_id: 12, action_id: 7 }],
    ['/api/debug/screen', 'POST', { model: 'sale.order', view_type: 'list' }],
    ['/api/debug/screen', 'POST', { model: 'res.partner', view_type: 'form' }],
    ['/api/debug/record', 'POST', { model: 'res.partner', id: 42 }],
  ])
  assert.deepEqual(calls[0][1].headers, { Accept: 'application/json', 'Content-Type': 'application/json' })
})

test('a 403 or 404 is a refusal that answers null, and no other request is tried', async () => {
  await inTurn([403, 404], async (status) => {
    let count = 0
    await withGlobals(
      {
        fetch: async () => {
          count += 1
          return reply(status, { error: { message: 'not for you' } })
        },
      },
      async () => {
        assert.equal(await debugScreen({ model: 'res.partner', viewType: 'form' }), null)
        assert.equal(count, 1)
        assert.equal(await debugRecord({ model: 'res.partner', id: 1 }), null)
      },
    )
    assert.equal(count, 2) // one request for each call and nothing after the refusal
  })
})

test('another failure keeps the message the server gave, or says the server cannot be reached', async () => {
  await withGlobals({ fetch: async () => reply(500, { error: { message: 'It broke.' } }) }, async () => {
    await assert.rejects(() => debugScreen({ model: 'x', viewType: 'form' }), /It broke\./u)
    await assert.rejects(() => debugRecord({ model: 'x', id: 1 }), /It broke\./u)
  })
  await withGlobals({ fetch: async () => reply(502, undefined) }, async () => {
    await assert.rejects(() => debugRecord({ model: 'x', id: 1 }), /The server answered 502/u)
  })
  await withGlobals(
    {
      fetch: async () => {
        throw new Error('down')
      },
    },
    async () => {
      await assert.rejects(() => debugScreen({ model: 'x', viewType: 'form' }), /cannot be reached/u)
    },
  )
})

test('a screen describes itself to the bug menu, and only the latest one clears it when it leaves', () => {
  assert.equal(bugScreen.model, '')
  assert.equal(recordOnScreen(), null)
  assert.equal(recordOnScreen({ record: null }), null)
  assert.deepEqual(recordOnScreen({ record: { keys: 1 } }), { keys: 1 })
  const live = { id: 7, name: 'Ada' }
  const first = effectScope()
  first.run(() =>
    useDebugScreen({
      model: 'res.partner',
      viewType: 'form',
      viewId: 4,
      actionId: 9,
      fields: { name: { type: 'char' } },
      record: () => live,
    }),
  )
  assert.equal(bugScreen.model, 'res.partner')
  assert.equal(bugScreen.viewType, 'form')
  assert.equal(bugScreen.viewId, 4)
  assert.equal(bugScreen.actionId, 9)
  assert.deepEqual(bugScreen.fields, { name: { type: 'char' } })
  assert.equal(recordOnScreen(), live)
  const second = effectScope()
  second.run(() => useDebugScreen({ model: 'sale.order', viewType: 'list', viewId: 10, actionId: 11, fields: {} }))
  assert.equal(bugScreen.model, 'sale.order')
  assert.equal(recordOnScreen(), null)
  first.stop()
  assert.equal(bugScreen.model, 'sale.order') // the screen that left first does not wipe the one now on
  assert.equal(bugScreen.viewId, 10)
  second.stop()
  assert.deepEqual(
    { model: bugScreen.model, viewType: bugScreen.viewType, viewId: bugScreen.viewId, actionId: bugScreen.actionId, fields: bugScreen.fields, record: bugScreen.record },
    { model: '', viewType: '', viewId: 0, actionId: 0, fields: {}, record: null },
  )
})

test('the fields table lists each field by name as fields_get names its label and relation', () => {
  const rows = panels.viewFieldRows({
    partner_id: { label: 'Customer', type: 'many2one', model: 'res.partner', required: true, readonly: false },
    total: { label: 'Total', type: 'float', computed: true, stored: true, readonly: true },
    code: { label: 'Code', type: 'char' },
  })
  assert.deepEqual(rows, [
    { name: 'code', string: 'Code', type: 'char', relation: '', required: false, readonly: false, stored: null },
    { name: 'partner_id', string: 'Customer', type: 'many2one', relation: 'res.partner', required: true, readonly: false, stored: null },
    { name: 'total', string: 'Total', type: 'float', relation: '', required: false, readonly: true, stored: true },
  ])
  // An Odoo-shaped description's string and relation stand when there is no label or model.
  assert.deepEqual(panels.viewFieldRows({ x: { string: 'Ex', type: 'many2one', relation: 'res.users', required: false, readonly: false, stored: false } }), [
    { name: 'x', string: 'Ex', type: 'many2one', relation: 'res.users', required: false, readonly: false, stored: false },
  ])
  assert.deepEqual(panels.viewFieldRows({}), [])
  assert.deepEqual(panels.viewFieldRows(null), [])
  assert.deepEqual(panels.VIEW_FIELD_COLUMNS.map((column) => column.name), ['name', 'string', 'type', 'relation', 'required', 'readonly', 'stored'])
  assert.deepEqual(panels.VIEW_FIELD_COLUMNS.filter((column) => column.kind === 'yes').map((column) => column.name), ['required', 'readonly', 'stored'])
})

test('the action, access rights and record rules tables draw the debug answer shapes', () => {
  assert.deepEqual(
    panels.actionFieldRows({ res_model: 'sale.order', views: [['form', 'form']], res_id: null, limit: 80, context: { a: 1 } }),
    [
      { name: 'context', value: '{"a":1}' },
      { name: 'limit', value: '80' },
      { name: 'res_id', value: '' },
      { name: 'res_model', value: 'sale.order' },
      { name: 'views', value: '[["form","form"]]' },
    ],
  )
  assert.deepEqual(panels.actionFieldRows(null), [])
  assert.deepEqual(panels.actionFieldRows({}), [])
  assert.deepEqual(panels.ACTION_FIELD_COLUMNS.map((column) => column.name), ['name', 'value'])

  const access = [
    { name: 'Partner', group: 'base.group_user', read: true, write: true, create: true, unlink: false },
    { name: 'Secret', group: ['base.group_system', 'sale.group'], read: true, write: false },
  ]
  assert.deepEqual(panels.accessRightRows(access), [
    { name: 'Partner', group: 'base.group_user', read: true, write: true, create: true, unlink: false },
    { name: 'Secret', group: 'base.group_system, sale.group', read: true, write: false, create: false, unlink: false },
  ])
  assert.deepEqual(panels.accessRightRows(null), [])
  assert.deepEqual(panels.accessRightRows([]), [])
  assert.deepEqual(panels.ACCESS_RIGHT_COLUMNS.map((column) => column.name), ['name', 'group', 'read', 'write', 'create', 'unlink'])

  const rules = [{ name: 'Own records', groups: ['base.group_user'], domain: "[('id', '=', uid)]", read: true, write: false, create: false, unlink: true }]
  assert.deepEqual(panels.recordRuleRows(rules), [
    { name: 'Own records', groups: 'base.group_user', domain: "[('id', '=', uid)]", read: true, write: false, create: false, unlink: true },
  ])
  assert.deepEqual(panels.recordRuleRows(null), [])
  assert.deepEqual(panels.RECORD_RULE_COLUMNS.map((column) => column.name), ['name', 'groups', 'domain', 'read', 'write', 'create', 'unlink'])

  const answer = {
    view: { id: 10, name: 'Form', arch: '<form/>', combined: '<form><x/></form>', inherited: [{ id: 11, name: 'Ext', app: 'sale', arch: '<data/>' }, { id: 12, arch: '<data/>' }] },
  }
  assert.deepEqual(panels.inheritedViews(answer), [
    { id: 11, name: 'Ext', app: 'sale', arch: '<data/>' },
    { id: 12, name: '', app: '', arch: '<data/>' },
  ])
  assert.deepEqual(panels.inheritedViews({ view: { inherited: null } }), [])
  assert.deepEqual(panels.inheritedViews(null), [])
})

test('record data draws the form record with the server kept values and metadata laid over it', () => {
  const form = { id: 3, name: 'Ada', partner_id: { id: 7, name: 'P' }, active: true }
  assert.deepEqual(panels.servedRecord(form, null), form)
  assert.deepEqual(panels.servedRecord(null, null), {})
  const answer = {
    id: 3,
    external_id: 'base.user_admin',
    create_uid: [2, 'Admin'],
    create_date: '2026-12-17 08:00:00',
    write_uid: false,
    write_date: '2026-12-17 09:00:00',
    values: { name: 'Ada Lovelace', active: false, count: 0 },
  }
  const served = panels.servedRecord(form, answer)
  assert.deepEqual(served, {
    id: 3,
    name: 'Ada Lovelace',
    partner_id: { id: 7, name: 'P' },
    active: false,
    count: 0,
    external_id: 'base.user_admin',
    create_uid: { id: 2, name: 'Admin' },
    create_date: '2026-12-17 08:00:00',
    write_uid: false,
    write_date: '2026-12-17 09:00:00',
  })
  const fields = panels.recordFactFields({
    id: { type: 'integer' },
    create_uid: { type: 'many2one', model: 'res.users' },
    create_date: { type: 'datetime' },
    write_uid: { type: 'many2one', model: 'res.users' },
    write_date: { type: 'datetime' },
    name: { type: 'char' },
    partner_id: { type: 'many2one', model: 'res.partner' },
    active: { type: 'boolean' },
    count: { type: 'integer' },
  })
  assert.deepEqual(fields.external_id, { type: 'char' })
  const rows = recordFacts(served, fields)
  assert.deepEqual(rows.slice(0, 5).map((row) => [row.name, row.value]), [
    ['id', '3'],
    ['create_uid', 'res.users,2'],
    ['create_date', '"2026-12-17 08:00:00"'],
    ['write_uid', 'false'],
    ['write_date', '"2026-12-17 09:00:00"'],
  ])
  assert.deepEqual(rows.find((row) => row.name === 'external_id'), { name: 'external_id', type: 'char', value: '"base.user_admin"' })
  assert.deepEqual(rows.find((row) => row.name === 'name'), { name: 'name', type: 'char', value: '"Ada Lovelace"' })
  assert.deepEqual(rows.find((row) => row.name === 'active'), { name: 'active', type: 'boolean', value: 'false' })
  assert.deepEqual(rows.find((row) => row.name === 'partner_id'), { name: 'partner_id', type: 'many2one', value: 'res.partner,7' })
  assert.deepEqual(panels.recordFactFields({}), { external_id: { type: 'char' } })
  assert.equal(panels.recordFactFields({ external_id: { type: 'char', label: 'Ext' } }).external_id.label, 'Ext')
})

const apiStubUrl = moduleOf(
  [
    'export const calls = []',
    'export let screenAnswer = null',
    'export let recordAnswer = null',
    'export function setAnswers(screen, record) { screenAnswer = screen; recordAnswer = record; calls.length = 0 }',
    "export async function debugScreen(query) { calls.push(['screen', query]); if (screenAnswer instanceof Error) throw screenAnswer; return screenAnswer }",
    "export async function debugRecord(query) { calls.push(['record', query]); if (recordAnswer instanceof Error) throw recordAnswer; return recordAnswer }",
  ].join('\n'),
)
const apiStub = await import(apiStubUrl)
const stub = (name) => moduleOf(`export default { name: '${name}' }`)
const DebugPanel = await loadComponent(new URL('../src/debug/DebugPanel.vue', import.meta.url), {
  './debug-api.js': apiStubUrl,
  './DebugTable.vue': stub('DebugTable'),
  './RecordFacts.vue': stub('RecordFacts'),
  './ViewTree.vue': stub('ViewTree'),
  '../shared/DialogBox.vue': stub('DialogBox'),
})

// Waits for the panel's immediate load to settle: the stubs' promises and Vue's watchers.
async function settled() {
  await settlePromises(8)
  await nextTick()
}

const panelWith = (entry, screen, admin, events = []) => DebugPanel.setup({ entry, screen, admin }, { emit: (name, ...args) => events.push([name, ...args]) })
const screenOf = (over = {}) => ({ model: 'res.partner', viewType: 'form', viewId: 10, actionId: 9, fields: {}, record: null, ...over })

test('the panels draw the answer shapes: fields, view trees, inherited views, search view, action and rights', async () => {
  // View fields and a non-admin's Record data ask nothing: the screen already has the fields and record.
  apiStub.setAnswers(null, null)
  const fields = { name: { label: 'Name', type: 'char', required: true, readonly: false }, email: { label: 'Email', type: 'char' }, total: { label: 'Total', type: 'float', stored: true, readonly: true } }
  const local = panelWith({ key: 'fields', label: 'View fields' }, screenOf({ fields }), false)
  assert.equal(local.loading.value, false)
  await settled()
  assert.equal(apiStub.calls.length, 0)
  assert.equal(local.refused.value, false)
  assert.deepEqual(local.fieldsRows.value.map((row) => row.name), ['email', 'name', 'total'])
  assert.deepEqual(local.fieldsColumns.value.map((column) => column.name), ['name', 'string', 'type', 'relation', 'required', 'readonly', 'stored'])
  const form = { id: 5, name: 'Ada', total: 3 }
  const localRecord = panelWith({ key: 'record', label: 'Record data' }, screenOf({ fields, record: form }), false)
  await settled()
  assert.equal(apiStub.calls.length, 0)
  assert.deepEqual(localRecord.factsRecord.value, form)
  assert.equal(localRecord.factsFields.value.external_id.type, 'char')

  // A Settings person's Record data asks debugRecord once and draws its metadata over the form's record.
  const kept = { id: 5, external_id: 'base.partner_admin', create_uid: [2, 'Admin'], create_date: '2026-12-17 08:00:00', write_uid: false, write_date: '2026-12-17 09:00:00', values: { name: 'Ada Lovelace' } }
  apiStub.setAnswers(null, kept)
  const remoteRecord = panelWith({ key: 'record', label: 'Record data' }, screenOf({ fields, record: form }), true)
  assert.equal(remoteRecord.loading.value, true)
  await settled()
  assert.deepEqual(apiStub.calls, [['record', { model: 'res.partner', id: 5 }]])
  assert.equal(remoteRecord.loading.value, false)
  assert.equal(remoteRecord.refused.value, false)
  assert.equal(remoteRecord.factsRecord.value.name, 'Ada Lovelace')
  assert.equal(remoteRecord.factsRecord.value.total, 3)
  assert.equal(remoteRecord.factsRecord.value.external_id, 'base.partner_admin')
  assert.deepEqual(remoteRecord.factsRecord.value.create_uid, { id: 2, name: 'Admin' })

  const answer = {
    view: {
      id: 10,
      name: 'Partner form',
      arch: '<form><field name="name"/></form>',
      combined: '<form><field name="name"/><sheet/></form>',
      inherited: [{ id: 11, name: 'Partner extension', app: 'sale', arch: '<data><field name="x"/></data>' }],
    },
    search: { id: 12, name: 'Partner search', arch: '<search><field name="name"/></search>', combined: '<search><field name="name"/><filter name="f"/></search>' },
    action: { id: 9, name: 'Partners', res_model: 'res.partner', domain: [] },
    access: [{ name: 'Partner', group: 'base.group_user', read: true, write: true, create: true, unlink: false }],
    rules: [{ name: 'Own', groups: ['base.group_user'], domain: "[('id', '=', uid)]", read: true, write: true, create: true, unlink: false }],
  }
  await inTurn(['view', 'combined', 'inherited', 'search', 'action', 'access', 'rules'], async (key) => {
    apiStub.setAnswers(answer, null)
    const panel = panelWith({ key, label: key }, screenOf(), true)
    await settled()
    assert.deepEqual(apiStub.calls, [['screen', { model: 'res.partner', viewType: 'form', viewId: 10, actionId: 9 }]], key)
    assert.equal(panel.refused.value, false, key)
    assert.equal(panel.problem.value, '', key)
    assert.deepEqual(panel.answer.value, answer, key)
    if (key === 'inherited') {
      assert.deepEqual(panel.inherited.value, [{ id: 11, name: 'Partner extension', app: 'sale', arch: '<data><field name="x"/></data>' }])
    }
    if (key === 'action') {
      assert.deepEqual(panel.actionRows.value.map((row) => row.name), ['domain', 'id', 'name', 'res_model'])
      assert.equal(panel.actionRows.value.find((row) => row.name === 'domain').value, '[]')
    }
    if (key === 'access') {
      assert.deepEqual(panel.accessRows.value, [{ name: 'Partner', group: 'base.group_user', read: true, write: true, create: true, unlink: false }])
    }
    if (key === 'rules') {
      assert.deepEqual(panel.ruleRows.value, [{ name: 'Own', groups: 'base.group_user', domain: "[('id', '=', uid)]", read: true, write: true, create: true, unlink: false }])
    }
  })
})

test('a refusal shows Not available and nothing else, and no other request is tried', async () => {
  apiStub.setAnswers(null, null)
  const view = panelWith({ key: 'view', label: 'View: form' }, screenOf(), true)
  await settled()
  assert.equal(view.refused.value, true)
  assert.equal(view.loading.value, false)
  assert.equal(view.problem.value, '')
  assert.equal(view.answer.value, null)
  assert.deepEqual(apiStub.calls, [['screen', { model: 'res.partner', viewType: 'form', viewId: 10, actionId: 9 }]])

  // A refused debugRecord does not fall back to the form record or ask debugScreen.
  apiStub.setAnswers(null, null)
  const record = panelWith({ key: 'record', label: 'Record data' }, screenOf({ record: { id: 5, name: 'Ada' } }), true)
  await settled()
  assert.equal(record.refused.value, true)
  assert.deepEqual(apiStub.calls, [['record', { model: 'res.partner', id: 5 }]])
})

test('a panel reports a failed request in words and keeps what the answer shapes need', async () => {
  apiStub.setAnswers(new Error('The server cannot be reached.'), null)
  const failed = panelWith({ key: 'access', label: 'Access rights' }, screenOf(), true)
  await settled()
  assert.equal(failed.refused.value, false)
  assert.equal(failed.problem.value, 'The server cannot be reached.')
  assert.equal(failed.loading.value, false)

  // An answer with no action (or no view) says so; an empty rights list is an empty table.
  apiStub.setAnswers({ view: null, search: null, action: null, access: [], rules: [] }, null)
  const none = panelWith({ key: 'action', label: 'Action' }, screenOf(), true)
  await settled()
  assert.equal(none.answer.value.action, null)
  assert.deepEqual(none.actionRows.value, [])
  assert.deepEqual(none.accessRows.value, [])
  assert.deepEqual(none.ruleRows.value, [])
  assert.deepEqual(none.inherited.value, [])
})

test('only debug-api.js asks the debug server, and no debug file writes HTML', () => {
  const folder = new URL('../src/debug/', import.meta.url)
  const names = readdirSync(folder).filter((name) => /\.(js|vue)$/u.test(name))
  assert.ok(names.includes('debug-api.js'))
  for (const name of names) {
    const source = sourceOf(new URL(name, folder))
    assert.doesNotMatch(source, /\bv-html\b|\binnerHTML\b|\bouterHTML\b|\binsertAdjacentHTML\b/u, `${name} writes text, not HTML`)
    if (name === 'debug-api.js') {
      assert.equal((source.match(/\bfetch\s*\(/gu) || []).length, 1)
    } else {
      assert.doesNotMatch(source, /\bfetch\s*\(|\bXMLHttpRequest\b/u, `${name} asks the server only through debug-api.js`)
    }
  }
  // The one caller of debug-api.js is the panel that draws its answers.
  const callers = names.filter((name) => name !== 'debug-api.js' && sourceOf(new URL(name, folder)).includes("from './debug-api.js'"))
  assert.deepEqual(callers, ['DebugPanel.vue'])
})

test('the top bar draws the bug button only on, its menu leaves last, and Settings links debug mode', () => {
  const read = (path) => sourceOf(new URL(path, import.meta.url))
  const app = read('../src/app/App.vue')
  assert.match(app, /import BugMenu from '\.\.\/debug\/BugMenu\.vue'/u)
  assert.match(app, /import DebugPanel from '\.\.\/debug\/DebugPanel\.vue'/u)
  assert.match(app, /import \{ debugMode, leaveDebugMode, screenChanges \} from '\.\.\/debug\/debug-mode\.js'/u)
  assert.match(app, /import \{ bugScreen, recordOnScreen \} from '\.\.\/debug\/debug-screen\.js'/u)
  assert.match(app, /<bug-menu v-if="debugMode\.on" :entries="bugMenuEntries" @pick="pickBugEntry"><\/bug-menu>/u)
  assert.match(app, /<debug-panel v-if="debugEntry" :entry="debugEntry" :screen="debugEntry\.screen" :admin="debugEntry\.admin" @close="closeDebugPanel"><\/debug-panel>/u)
  assert.match(app, /<router-view v-else :key="state\.epoch"><\/router-view>/u)
  assert.match(app, /if \(!debugMode\.on\) \{\s*return \[\]\s*\}/u)
  assert.match(app, /const RUNS = \{ leave: leaveDebugMode, edit: editScreen, editsearch: editSearch, changes: \(\) => showChanges\(!screenChanges\.on\) \}/u)

  const settings = read('../src/settings/SettingsView.vue')
  assert.match(settings, /import \{ debugAddress, debugMode \} from '\.\.\/debug\/debug-mode\.js'/u)
  assert.match(settings, /const developerTools = model === 'res\.config\.settings'/u)
  assert.match(settings, /<div v-if="developerTools" class="settings-developer">/u)
  assert.match(settings, /<a class="btn link settings-developer-link" :href="debugAddress\(!debugMode\.on\)">\{\{ debugMode\.on \? t\('Deactivate'\) : t\('Activate the developer tools'\) \}\}<\/a>/u)

  // Every screen with a model says what the bug menu needs; the view type is its own kind.
  const screens = [
    ['../src/forms/FormView.vue', "viewType: 'form'"],
    ['../src/lists/ListView.vue', "viewType: kind || 'list'"],
    ['../src/boards/KanbanView.vue', "viewType: kind || 'kanban'"],
    ['../src/charts/PivotView.vue', "viewType: kind || 'pivot'"],
    ['../src/charts/GraphView.vue', "viewType: drawnAs || 'graph'"],
    ['../src/calendar/CalendarView.vue', "viewType: kind || 'calendar'"],
    ['../src/calendar/GanttView.vue', "viewType: kind || 'gantt'"],
    ['../src/chatter/ActivityView.vue', "viewType: drawnAs || 'activity'"],
    ['../src/settings/SettingsView.vue', "viewType: 'form'"],
  ]
  for (const [file, type] of screens) {
    const source = read(file)
    assert.match(source, /import \{ useDebugScreen \} from '\.\.\/debug\/debug-screen\.js'/u, `${file} imports the bug menu's screen description`)
    assert.match(source, /useDebugScreen\((?:\{|\(\) => \(\{)/u, `${file} describes itself to the bug menu`)
    assert.ok(source.includes(type), `${file} tells the bug menu its view type`)
  }
  // The form tells the bug menu about the record it holds, and only once it has read it.
  assert.match(read('../src/forms/FormView.vue'), /record: \(\) => \(form\.id && version\.value && !missing\.value \? \{ \.\.\.form\.values, id: form\.id \} : null\)/u)
  assert.match(read('../src/forms/FormView.vue'), /fields,\s*record: \(\) =>/u)
})

test('the panel template draws every answer shape with the drawn components, as text and trees only', () => {
  const source = sourceOf(new URL('../src/debug/DebugPanel.vue', import.meta.url))
  assert.doesNotMatch(source, /\bv-html\b|\binnerHTML\b|\bfetch\s*\(|\bXMLHttpRequest\b/u)
  assert.match(source, /import \{ debugRecord, debugScreen \} from '\.\/debug-api\.js'/u)
  assert.match(source, /<dialog-box :title="entry\.label" wide tall @close="\$emit\('close'\)">/u)
  assert.match(source, /<p v-if="refused" class="debug-unavailable">\{\{ t\('Not available'\) \}\}<\/p>/u)
  assert.match(source, /<debug-table :columns="fieldsColumns" :rows="fieldsRows"><\/debug-table>/u)
  assert.match(source, /<record-facts :record="factsRecord" :fields="factsFields"><\/record-facts>/u)
  assert.match(source, /<view-tree :arch="answer\.view\.arch \|\| ''"><\/view-tree>/u)
  assert.match(source, /<view-tree v-if="answer\.view" :arch="answer\.view\.combined \|\| ''"><\/view-tree>/u)
  assert.match(source, /<view-tree :arch="answer\.search\.arch \|\| ''"><\/view-tree>/u)
  assert.match(source, /<view-tree :arch="answer\.search\.combined"><\/view-tree>/u)
  assert.match(source, /<view-tree :arch="one\.arch"><\/view-tree>/u)
  assert.match(source, /\{\{ one\.name \}\} <span class="debug-inherited-app muted">\{\{ one\.app \}\}<\/span>/u)
  assert.match(source, /<debug-table v-if="answer\.action" :columns="actionColumns" :rows="actionRows"><\/debug-table>/u)
  assert.match(source, /<debug-table :columns="accessColumns" :rows="accessRows"><\/debug-table>/u)
  assert.match(source, /<debug-table :columns="ruleColumns" :rows="ruleRows"><\/debug-table>/u)
  // A refused answer is drawn alone: the later branches only show once no refusal or failure is there.
  assert.ok(source.indexOf('v-if="refused"') < source.indexOf('v-else-if="answer"'))
  // The tables' own answers come from the panel helpers, never from the template.
  assert.match(source, /const fieldsRows = computed\(\(\) => viewFieldRows\(props\.screen\.fields\)\)/u)
  assert.match(source, /const actionRows = computed\(\(\) => actionFieldRows\(answer\.value && answer\.value\.action\)\)/u)
  assert.match(source, /const accessRows = computed\(\(\) => accessRightRows\(answer\.value && answer\.value\.access\)\)/u)
  assert.match(source, /const ruleRows = computed\(\(\) => recordRuleRows\(answer\.value && answer\.value\.rules\)\)/u)
  // Views are read here, never changed: nothing offers Edit until Studio says how views are edited (the owner, 2026-12-19).
  assert.match(source, /<h3 class="debug-section-name">\{\{ t\('View as written'\) \}\}<\/h3>/u)
  assert.doesNotMatch(source, /startEdit|<xml-editor|saveDebugView|t\('Edit'\)/u)
  // The finished view tree follows both written trees and shows the combined XML.
  assert.match(source, /<h3 class="debug-inherited-name">\{\{ t\('Finished view'\) \}\}<\/h3>\s*<view-tree :arch="answer\.view\.combined"><\/view-tree>/u)
})
