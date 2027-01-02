// Unit tests of typing in a list's rows (rowediting.js) and of what changes to a record have in common (editing.js).
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { rememberValues } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { changedValues, missingFields, reactions, startingValues } = await import('../src/forms/editing.js')
const { valuesAsShown } = await import('../src/shared/shown-values.js')
const { rowEditing } = await import('../src/lists/rowediting.js')
const { showWarning, state } = await import('../src/shared/store.js')
const { listOf, trailOf } = await import('../src/shared/trail.js')
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  name: { name: 'name', label: 'Name', type: 'char', required: true },
  color: { name: 'color', label: 'Colour', type: 'integer' },
  code: { name: 'code', label: 'Code', type: 'char', readonly: true },
  tag_ids: { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 't' },
  line_ids: { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'l' },
}
const names = Object.keys(fields)

afterEach(() => {
  state.message = null
})

// A server of one table, and a list on it; `asked` holds what was asked to be written.
function list() {
  const table = new Map([[1, { id: 1, name: 'One', color: 1, code: 'a', tag_ids: [], line_ids: [] }], [2, { id: 2, name: 'Two', color: 2, code: 'b', tag_ids: [], line_ids: [] }]])
  const asked = []
  api.model = async (model, action, body) => {
    if (action === 'default_get') {
      return { values: { color: 7 } }
    }
    if (action === 'read') {
      return { records: body.ids.map((id) => structuredClone(table.get(id))) }
    }
    if (action === 'onchange') {
      if (body.values.name === 'Warned') {
        return { value: { color: 9, unknown: 1 }, warning: { title: 'Careful', message: 'First\nSecond', type: 'dialog' } }
      }
      if (body.values.name === 'Noted') {
        return { value: { color: 8 }, warning: { title: 'Heads up', message: 'First\nSecond', type: 'notification' } }
      }
      if (body.values.name === 'Broken') {
        throw new Error('no')
      }
      return { value: body.field === 'name' && body.values.name === 'Red' ? { color: 5, unknown: 1 } : {} }
    }
    asked.push([action, body])
    if (body.values.name === 'refused') {
      throw new Error('no')
    }
    const id = action === 'create' ? table.size + 1 : body.ids[0]
    table.set(id, { ...(table.get(id) || { id, code: 'new', color: null, tag_ids: [], line_ids: [] }), ...body.values })
    return { id }
  }
  const records = [structuredClone(table.get(1)), structuredClone(table.get(2))]
  const saved = []
  const editing = rowEditing({ model: 'm', fields, names, defaults: { default_color: 3 }, records: () => records, added: (record) => records.push(record) })
  editing.whenSaved(() => saved.push(1))
  return { editing, records, asked, saved }
}

test('what changed is said for what can be changed, as the server takes it', () => {
  const before = { name: 'One', color: 1, code: 'a', tag_ids: [1], line_ids: [1] }
  assert.deepEqual(changedValues(before, before, fields, names), {})
  assert.deepEqual(changedValues({ name: 'Two', color: 1, code: 'b', tag_ids: [1, 2], line_ids: [] }, before, fields, names), { name: 'Two', tag_ids: [1, 2] })
  assert.deepEqual(missingFields({ name: '', code: null }, fields, names), ['name'])
  assert.deepEqual(missingFields({ name: 'x' }, fields, names), [])
})

test('what a save says the screen showed keeps links as read, none as null, and leaves out lines and unchanged fields', () => {
  const shownFields = {
    name: { name: 'name', type: 'char' },
    parent_id: { name: 'parent_id', type: 'many2one' },
    owner_id: { name: 'owner_id', type: 'many2one' },
    count: { name: 'count', type: 'integer' },
    flag: { name: 'flag', type: 'boolean' },
    tag_ids: { name: 'tag_ids', type: 'many2many' },
    line_ids: { name: 'line_ids', type: 'one2many' },
  }
  const original = { name: 'One', parent_id: { id: 7, name: 'Seven' }, owner_id: null, count: null, flag: false, tag_ids: [1, 2], line_ids: [3] }
  const changed = changedValues({ ...original, name: 'Two', parent_id: 9, owner_id: 4, count: 3, flag: true, tag_ids: [1], line_ids: [] }, original, shownFields, Object.keys(shownFields))
  assert.deepEqual(changed, { name: 'Two', parent_id: 9, owner_id: 4, count: 3, flag: true, tag_ids: [1] })
  assert.deepEqual(valuesAsShown(changed, original, shownFields), { name: 'One', parent_id: { id: 7, name: 'Seven' }, owner_id: null, count: null, flag: false })
  // Only what the save changes is said: an untouched field is not there.
  assert.deepEqual(valuesAsShown({ name: 'Two' }, original, shownFields), { name: 'One' })
})

test('a new record starts with the model values, then those of the action', async () => {
  list()
  const start = await startingValues('m', fields, names, { default_color: 3, default_nothing: 1 })
  assert.deepEqual(start.own, { name: null, color: 7, code: null, tag_ids: [], line_ids: [] })
  assert.deepEqual(start.values, { ...start.own, color: 3 })
})

test('a new record starts with what the model makes of its first values, never against what the action gives', async () => {
  const asked = []
  let answer = { value: { color: 9, code: 'worked out', tag_ids: [4], unknown: 1 }, warning: { title: 'Careful', message: 'Look', type: 'dialog' } }
  api.model = async (model, action, body) => {
    asked.push([action, body])
    return action === 'default_get' ? { values: { name: 'First', color: 7 } } : answer
  }
  const start = await startingValues('m', fields, names, { default_name: 'Given', other: 1 }, { beside: { parent_id: 5 } })
  // Told: what there is a value for; one that is empty is left to the model. No field is named: nothing was changed.
  assert.deepEqual(asked[1], ['onchange', { values: { name: 'Given', color: 7, parent_id: 5 }, context: { default_name: 'Given', other: 1 } }])
  assert.deepEqual(start.own, { name: 'First', color: 7, code: null, tag_ids: [], line_ids: [] })
  assert.deepEqual(start.values, { name: 'Given', color: 9, code: 'worked out', tag_ids: [], line_ids: [] })
  assert.equal(start.warning.message, 'Look')
  answer = { value: { name: 'Other' } }
  assert.equal((await startingValues('m', fields, names, { default_name: 'Given' })).values.name, 'Given')
  answer = { value: { color: 9, code: 'worked out' } }
  const unsaved = await startingValues('m', fields, names, {}, { saved: ['name'] })
  assert.deepEqual([unsaved.values.color, unsaved.values.code], [7, 'worked out'], 'what is not saved stays as the server will start it')
  answer = Promise.reject(new Error('no'))
  assert.deepEqual((await startingValues('m', fields, names, {})).values, { name: 'First', color: 7, code: null, tag_ids: [], line_ids: [] })
})

test('links that only the model works out are taken over from its answer, for a domain that asks for them; lists a person fills are not', async () => {
  const offered = { ...fields, offered_ids: { name: 'offered_ids', type: 'many2many', readonly: true }, seen_ids: { name: 'seen_ids', type: 'one2many', readonly: true } }
  const all = [...names, 'offered_ids', 'seen_ids']
  api.model = async (model, action) => (action === 'default_get' ? { values: { name: 'First' } } : { value: { offered_ids: [4, 5], seen_ids: [6], tag_ids: [7], line_ids: [8] } })
  const { values } = await startingValues('m', offered, all, {})
  assert.deepEqual([values.offered_ids, values.seen_ids, values.tag_ids, values.line_ids], [[4, 5], [], [], []])
  assert.deepEqual((await reactions('m', 0, { ...values, offered_ids: [1] }, offered, all, 'name')).values, { offered_ids: [4, 5] })
  assert.deepEqual(changedValues({ ...values, offered_ids: [4] }, values, offered, all, new Set(['offered_ids'])), {}, 'and are never saved')
})

test('a new row left as it opened is dropped, whatever it started with', async () => {
  const { editing, asked } = list()
  await editing.add()
  assert.equal(editing.row.value.values.color, 3)
  assert.equal(editing.dirty(), false)
  assert.equal(await editing.leave(), true)
  assert.deepEqual([editing.row.value, asked], [null, []])
})

test('a new row says what was chosen for it, also where the model starts with the same; a saved row only what changed', async () => {
  const { editing, records, asked } = list()
  await editing.add()
  editing.set('name', 'Red')
  await editing.react('name')
  assert.equal(editing.row.value.values.color, 5)
  editing.set('color', 7) // what the model starts with, chosen again after its reaction made it another
  assert.equal(await editing.leave(), true)
  assert.deepEqual(asked.map(([action, body]) => [action, body.values]), [['create', { name: 'Red', color: 7 }]])
  await editing.edit(records[0])
  editing.set('color', 1) // as it was
  editing.set('name', 'Other')
  assert.equal(await editing.leave(), true)
  assert.deepEqual(asked[1][1].values, { name: 'Other' })
})

test('reactions keeps only the fields the form shows of the values, and passes the warning on with them', async () => {
  list()
  assert.deepEqual(await reactions('m', 0, { name: 'Warned', color: 1 }, fields, names, 'name'), {
    values: { color: 9 },
    warning: { title: 'Careful', message: 'First\nSecond', type: 'dialog' },
  })
  assert.deepEqual(await reactions('m', 0, { name: 'Plain', color: 1 }, fields, names, 'name'), { values: {}, warning: null })
  assert.deepEqual(await reactions('m', 0, { name: 'Red', color: 1 }, fields, names, 'name'), { values: { color: 5 }, warning: null })
  assert.deepEqual(await reactions('m', 0, { name: 'Broken', color: 1 }, fields, names, 'name'), { values: {}, warning: null })
  // What was typed while the answer was on its way stays.
  const held = { name: 'Red', color: 1 }
  const asked = reactions('m', 0, held, fields, names, 'name')
  held.color = 8
  assert.deepEqual(await asked, { values: {}, warning: null })
  // A field that cannot react, or is not of the form, asks nothing.
  assert.deepEqual(await reactions('m', 0, { name: 'Warned', color: 1, tag_ids: [1] }, fields, names, 'tag_ids'), { values: {}, warning: null })
  assert.deepEqual(await reactions('m', 0, { name: 'Warned', color: 1 }, fields, names, 'nope'), { values: {}, warning: null })
})

test('a value the model answers for a field a row only reads and does not save is not taken over', async () => {
  const { records } = list()
  const editing = rowEditing({ model: 'm', fields, names: ['name'], read: ['name', 'color'], defaults: {}, records: () => records })
  await editing.edit(records[0])
  editing.set('name', 'Red')
  await editing.react('name')
  assert.deepEqual([editing.row.value.values.color, [...editing.row.value.chosen]], [1, ['name']])
  editing.discard()
})

test('showWarning shows a dialog with one button or a notification, and nothing without a warning', () => {
  state.message = { kind: 'ok', text: 'kept' }
  showWarning(null)
  assert.equal(state.message.text, 'kept')
  showWarning({ title: 'Look', message: 'One\nTwo', type: 'dialog' })
  assert.deepEqual([state.question.title, state.question.text, state.question.one], ['Look', 'One\nTwo', true])
  state.question.reply(false)
  assert.equal(state.question, null)
  showWarning({ title: 'Look', message: 'No type' })
  assert.deepEqual([state.question.title, state.question.text, state.question.one], ['Look', 'No type', true])
  state.question.reply(false)
  assert.equal(state.question, null)
  showWarning({ title: 'Look', message: 'One\nTwo', type: 'notification' })
  assert.equal(state.message.kind, 'warning')
  assert.equal(state.message.text, 'Look: One\nTwo')
})

test('a row is saved with only what changed when the next one is opened', async () => {
  const { editing, records, asked, saved } = list()
  await editing.edit(records[0], 1)
  assert.equal(editing.row.value.at, 1)
  editing.set('name', 'Uno')
  assert.equal(records[0].name, 'One') // the list shows the old name until it is saved
  await editing.next(1)
  assert.deepEqual(asked, [['write', { ids: [1], values: { name: 'Uno' }, was: { name: 'One' } }]])
  assert.equal(records[0].name, 'Uno')
  assert.equal(editing.row.value.id, 2)
  await editing.next(0) // nothing typed: nothing asked; and the last row has none after it
  assert.equal(asked.length, 1)
  assert.equal(saved.length, 1)
  assert.equal(editing.row.value, null)
})

test('what cannot be saved stays open, and Escape drops it', async () => {
  const { editing, records, asked } = list()
  await editing.edit(records[0])
  editing.set('name', '')
  await editing.edit(records[1])
  assert.equal(editing.row.value.id, 1)
  assert.match(state.message.text, /Name/u)
  editing.set('name', 'refused')
  assert.equal(await editing.leave(), false)
  assert.equal(editing.row.value.values.name, 'refused')
  editing.discard()
  assert.equal(await editing.leave(), true)
  assert.equal(records[0].name, 'One')
  assert.equal(asked.length, 1)
})

test('a row changed meanwhile is put back, read again and says why', async () => {
  const table = new Map([[1, { id: 1, name: 'One', color: 1, code: 'a', tag_ids: [], line_ids: [] }]])
  const asked = []
  const records = [structuredClone(table.get(1))]
  const saved = []
  const putBack = rememberValues(api, 'model')
  const putBackTimer = rememberValues(globalThis, 'setTimeout')
  globalThis.setTimeout = () => 0 // the message bar's timer would keep the test process waiting
  api.model = async (model, action, body) => {
    asked.push([action, structuredClone(body)])
    if (action === 'read') {
      return { records: table.has(body.ids[0]) ? [structuredClone(table.get(body.ids[0]))] : [] }
    }
    if (action === 'write') {
      if (body.was && body.was.name === 'One') {
        table.set(1, { ...table.get(1), name: 'Theirs' })
        throw Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
          kind: 'ChangedMeanwhile',
          details: { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } },
        })
      }
      Object.assign(table.get(body.ids[0]), body.values)
      return {}
    }
    throw new Error(`unexpected ${action}`)
  }
  try {
    const editing = rowEditing({ model: 'm', fields, names, defaults: {}, records: () => records })
    editing.whenSaved(() => saved.push(1))
    await editing.edit(records[0])
    editing.set('name', 'Mine')
    assert.equal(await editing.leave(), false)
    assert.equal(editing.row.value, null, 'the row being typed in is put back')
    assert.equal(records[0].name, 'Theirs', 'the record is read again')
    assert.equal(saved.length, 0)
    assert.match(state.message.text, /Somebody else saved this record since it was shown here/u)
    assert.deepEqual(asked[0], ['write', { ids: [1], values: { name: 'Mine' }, was: { name: 'One' } }])
    assert.deepEqual(asked[1], ['read', { ids: [1], fields: names }])
  } finally {
    putBackTimer()
    putBack()
  }
})

test('new rows follow one another, and one with nothing typed goes again', async () => {
  const { editing, records, asked } = list()
  await editing.add()
  assert.equal(editing.row.value.values.color, 3)
  editing.set('name', 'Red')
  editing.react('name') // the model sets the colour; the save waits for it
  const both = [editing.leave(), editing.leave()]
  assert.deepEqual(await Promise.all(both), [true, true])
  assert.deepEqual(asked, [['create', { values: { name: 'Red', color: 5 }, context: { default_color: 3 } }]])
  assert.deepEqual(records.map((record) => record.name), ['One', 'Two', 'Red'])
  await editing.add()
  editing.set('color', 7) // the model's own value again: nothing changed
  await editing.leave()
  assert.equal(records.length, 3)
  await editing.add()
  editing.set('name', 'Blue')
  await editing.next(0)
  assert.equal(editing.row.value.id, 0)
  assert.equal(editing.row.value.values.name, null)
})

test('a row shows a dialog warning after taking the values the model set with it', async () => {
  const { editing, records } = list()
  await editing.edit(records[0])
  editing.set('name', 'Warned')
  await editing.react('name')
  assert.equal(editing.row.value.values.color, 9)
  assert.deepEqual([state.question.title, state.question.text, state.question.one], ['Careful', 'First\nSecond', true])
  state.question.reply(false)
  assert.equal(state.question, null)
  editing.discard()
})

test('a row shows a notification warning with its title in the message bar', async () => {
  const { editing, records } = list()
  await editing.edit(records[0])
  editing.set('name', 'Noted')
  await editing.react('name')
  assert.equal(editing.row.value.values.color, 8)
  assert.equal(state.message.kind, 'warning')
  assert.equal(state.message.text, 'Heads up: First\nSecond')
  editing.discard()
})

const viewFields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  type: { name: 'type', label: 'Type', type: 'selection', selection: [['contact', 'Contact'], ['company', 'Company'], ['person', 'Person']] },
  email: { name: 'email', label: 'Email', type: 'char' },
  code: { name: 'code', label: 'Code', type: 'char', required: true },
  note: { name: 'note', label: 'Note', type: 'char', required: true },
  active: { name: 'active', label: 'Active', type: 'boolean' },
}
const viewNames = Object.keys(viewFields)

test('a field the view marks required is asked for only while it shows and can be typed in', () => {
  const arch = parseXml(`<form>
    <field name="name" required="type == 'contact'" readonly="type == 'company'"/>
    <field name="type"/>
  </form>`)
  assert.deepEqual(missingFields({ name: '', type: 'contact' }, viewFields, viewNames, arch), ['name'])
  assert.deepEqual(missingFields({ name: null, type: 'contact' }, viewFields, viewNames, arch), ['name'])
  assert.deepEqual(missingFields({ name: undefined, type: 'contact' }, viewFields, viewNames, arch), ['name'])
  assert.deepEqual(missingFields({ name: 'Ada', type: 'contact' }, viewFields, viewNames, arch), [])
  assert.deepEqual(missingFields({ name: '', type: 'company' }, viewFields, viewNames, arch), [])
  assert.deepEqual(missingFields({ name: '', type: 'person' }, viewFields, viewNames, arch), [])
})

test('a model-required field is not asked for where the view hides it or a group or page around it', () => {
  const arch = parseXml(`<form>
    <field name="type"/>
    <group invisible="type == 'company'"><field name="name"/></group>
    <notebook><page name="details" invisible="type == 'contact'"><field name="code"/></page></notebook>
  </form>`)
  const requiredFields = { ...viewFields, name: { ...viewFields.name, required: true } }
  assert.deepEqual(missingFields({ type: 'company', name: '', code: '' }, requiredFields, viewNames, arch), ['code'])
  assert.deepEqual(missingFields({ type: 'contact', name: '', code: '' }, requiredFields, viewNames, arch), ['name'])
  assert.deepEqual(missingFields({ type: 'person', name: '', code: '' }, requiredFields, viewNames, arch), ['name', 'code'])
  assert.deepEqual(missingFields({ type: 'company', name: '', code: 'A' }, requiredFields, viewNames, arch), [])
  const hiddenColumn = parseXml('<list><field name="note" column_invisible="True"/></list>')
  assert.deepEqual(missingFields({ note: '' }, viewFields, viewNames, hiddenColumn), [])
  const shownColumn = parseXml('<list><field name="note"/></list>')
  assert.deepEqual(missingFields({ note: '' }, viewFields, viewNames, shownColumn), ['note'])
})

test('an inline row is held to the required and hidden conditions of its list view', async () => {
  const listArch = parseXml(`<list editable="bottom">
    <field name="name" required="type == 'contact'"/>
    <field name="type"/>
    <field name="code" invisible="type == 'contact'"/>
    <field name="note" column_invisible="True"/>
  </list>`)
  const saved = []
  const records = []
  const asked = []
  const putBack = rememberValues(api, 'model')
  const putBackTimer = rememberValues(globalThis, 'setTimeout')
  globalThis.setTimeout = () => 0 // the message bar's timer would keep the test process waiting
  api.model = async (model, action, body) => {
    if (action === 'default_get') {
      return { values: {} }
    }
    asked.push([action, body])
    if (action === 'create') {
      const id = saved.length + 1
      saved.push({ id, ...body.values })
      return { id }
    }
    if (action === 'read') {
      return { records: saved.filter((one) => body.ids.includes(one.id)).map((one) => ({ name: null, type: null, code: null, ...one })) }
    }
    return {}
  }
  try {
    const editing = rowEditing({ model: 'm', fields: viewFields, names: ['name', 'type', 'code', 'note'], arch: listArch, defaults: {}, records: () => records, added: (record) => records.push(record) })
    await editing.add()
    editing.set('type', 'contact')
    state.message = null
    assert.equal(await editing.leave(), false)
    assert.equal(state.message.text, 'Fill in: Name')
    assert.ok(editing.row.value, 'the row stays open')
    assert.equal(records.length, 0)
    editing.set('name', 'Ada')
    assert.equal(await editing.leave(), true)
    assert.equal(editing.row.value, null)
    assert.deepEqual(asked.map(([action]) => action), ['onchange', 'create', 'read'])
    assert.deepEqual(asked[1][1].values, { name: 'Ada', type: 'contact' })
    assert.equal(records[0].name, 'Ada')
  } finally {
    putBackTimer()
    putBack()
  }
})

test('the records of a list are told from those of another by where it stands', () => {
  const at = (action, trail) => listOf(trailOf({ name: 'action', params: { action, trail } }))
  assert.equal(at('6', ['12']), at('6', []))
  assert.notEqual(at('6', ['12']), at('7', ['12']))
  assert.notEqual(at('6', ['12', 't', '9', '44']), at('6', ['13', 't', '9', '44']))
})
