// Unit tests of a button of the view over a record: a record its own method deleted is left, as after Delete; one that somebody
// else deleted is said to be gone, and one that is still there is read again.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { mountForm } from './form-screen.js'

const { parseXml } = await import('../src/views/xml.js')
const fields = { name: { name: 'name', label: 'Name', type: 'char' } }
const button = { tag: 'button', attrs: { name: 'action_drop', type: 'object' } }

// Opens the record 4 and presses its button. `press`: what the method does to the records there are.
async function pressed(press) {
  const there = new Map([[4, { id: 4, name: 'Front page' }]])
  let reads = 0
  const model = async (of, action, { ids }) => {
    if (action === 'read') {
      reads += 1
      return { records: ids.filter((id) => there.has(id)).map((id) => ({ ...there.get(id) })) }
    }
    if (action === 'call/action_drop') {
      return { result: press(there) }
    }
    throw new Error(`the form asked for an unexpected ${action}`)
  }
  const { app, state, pushed, drawingWentWrong } = await mountForm({
    model: 'm',
    screens: { fields, form: parseXml('<form><field name="name"/></form>'), may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [] },
    recordId: 4,
    action: null,
    trail: { action: 1, record: 4, links: [], from: null },
    crumbs: [],
  }, { model })
  await app._instance.provides.form.press(button)
  const seen = { left: pushed.length, missing: state.missing, name: state.form.values.name, reads, notices: globalThis.__form.notices }
  assert.deepEqual(drawingWentWrong(), [])
  app.unmount()
  return seen
}

test('Duplicate is in the gear of a form, but not where its view or the person\'s rights leave it out', async () => {
  const offers = async (said, create = true) => {
    const { app, state } = await mountForm({
      model: 'm',
      screens: { fields, form: parseXml(`<form ${said}><field name="name"/></form>`), may: { create, write: true, unlink: true }, actions: [], documents: [], printers: [] },
      recordId: 4,
      action: { id: 1, context: {} },
      trail: { action: 1, record: 4, links: [], from: null },
      crumbs: [],
    }, { model: async () => ({ records: [{ id: 4, name: 'Front page' }] }) })
    const labels = state.gear.flatMap((part) => part.items.map((one) => one.label))
    app.unmount()
    return labels.includes('Duplicate')
  }
  assert.deepEqual([await offers(''), await offers('duplicate="0"'), await offers('create="0"'), await offers('duplicate="1"', false)], [true, false, false, false])
})

test('a button of a kept action, and one in a new line, save the record first and then run on what was saved', async () => {
  const asked = []
  const lineOf = { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line', inverse: 'order_id' }
  let lines = [5]
  const model = async (of, action, body) => {
    asked.push([of, action, body.ids, body.action])
    if (action === 'write') {
      lines = [5, 8]
    }
    return action === 'read' ? { records: [{ id: 4, name: 'Front page', line_ids: lines }] } : { result: null }
  }
  const { app, form, drawingWentWrong } = await mountForm({
    model: 'm',
    screens: { fields: { ...fields, line_ids: lineOf }, form: parseXml('<form><field name="name"/><field name="line_ids"/></form>'), may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [] },
    recordId: 4,
    action: null,
    trail: { action: 1, record: 4, links: [], from: null },
    crumbs: [],
  }, { model })
  await form.press({ tag: 'button', attrs: { type: 'action', name: 'ir.actions.server,12' } })
  assert.deepEqual(asked.find(([, action]) => action === 'run_action'), ['m', 'run_action', [4], 12])
  const line = { key: 1, id: 0, values: {}, original: {}, removed: false }
  form.lines.line_ids = [{ key: 2, id: 5, values: {}, original: {}, removed: false }, line]
  form.lineFields.line_ids = {}
  form.touched += 1
  asked.length = 0
  await form.pressLine({ tag: 'button', attrs: { type: 'object', name: 'begin' } }, 'line', 'line_ids', form.lines.line_ids[1])
  const done = asked.map(([of, action, ids]) => [of, action, ids])
  assert.deepEqual(done.filter(([, action]) => action === 'write' || action === 'call/begin'), [['m', 'write', [4]], ['line', 'call/begin', [8]]])
  assert.deepEqual(drawingWentWrong(), [])
  app.unmount()
})

test('a record that its own button deleted is left', async () => {
  const seen = await pressed((there) => {
    there.delete(4)
    return null
  })
  assert.equal(seen.left, 1)
})

test('one that is still there is read again and stays', async () => {
  const seen = await pressed((there) => {
    there.set(4, { id: 4, name: 'Shop' })
    return null
  })
  assert.deepEqual(seen, { left: 0, missing: false, name: 'Shop', reads: 2, notices: [] })
})

test('a button that was refused does not leave: a record gone meanwhile is said to be gone', async () => {
  const seen = await pressed((there) => {
    there.delete(4)
    throw new Error('It is gone.')
  })
  assert.deepEqual([seen.left, seen.missing, seen.notices], [0, true, ['It is gone.']])
})
