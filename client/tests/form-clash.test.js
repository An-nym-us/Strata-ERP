// Unit tests of a form whose save says what the screen showed, and of the theirs/mine panel when
// somebody else saved first: the typed value stays, theirs can be kept or taken, and the next save
// says which value it showed. The form's own template is drawn, so a name it uses that the form does not give fails here.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { nextTick } from 'vue'
import { componentFile, mountForm } from './form-screen.js'
import { sourceOf } from './component.js'
import { waitUntil } from './waiting.js'

const read = (path) => sourceOf(new URL(path, import.meta.url))
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  parent_id: { name: 'parent_id', label: 'Parent', type: 'many2one', model: 'res.partner' },
  note: { name: 'note', label: 'Note', type: 'char' },
}
const arch = parseXml('<form><field name="name"/><field name="parent_id"/><field name="note"/></form>')

// A server of one record: a write with a clash changes the stored record to theirs and is refused
// once; every other write is kept. `calls` is what the form asked.
function serverOf(record, clash = null) {
  const table = new Map([[record.id, structuredClone(record)]])
  const calls = []
  let pending = clash
  const answer = async (_model, action, body) => {
    calls.push([action, structuredClone(body)])
    if (action === 'read') {
      return { records: table.has(body.ids[0]) ? [structuredClone(table.get(body.ids[0]))] : [] }
    }
    if (action === 'onchange') {
      return { value: {}, warning: null }
    }
    if (action === 'write') {
      if (pending) {
        const { theirs, by } = pending
        pending = null
        Object.assign(table.get(body.ids[0]), structuredClone(theirs))
        throw Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
          kind: 'ChangedMeanwhile',
          details: { theirs: structuredClone(theirs), by },
        })
      }
      // A link is sent as its id and read back as { id, name }, as the server does.
      const values = Object.fromEntries(Object.entries(body.values).map(([name, value]) => [name, fields[name].type === 'many2one' && typeof value === 'number' ? { id: value, name: `#${value}` } : value]))
      Object.assign(table.get(body.ids[0]), structuredClone(values))
      return { ok: true }
    }
    throw new Error(`the form asked for an unexpected ${action}`)
  }
  return {
    table,
    calls,
    model: answer,
    writes: () => calls.filter(([action]) => action === 'write'),
    clashNext: (theirs, by) => {
      pending = { theirs, by }
    },
  }
}

async function openForm({ record, clash = null, form = arch }) {
  const server = serverOf(record, clash)
  const props = {
    model: 'm',
    screens: { fields, form, may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [] },
    recordId: record.id,
    action: null,
    trail: { action: 1, record: record.id, links: [], from: null },
    crumbs: [],
  }
  return { ...(await mountForm(props, server)), server }
}

const original = { id: 1, name: 'Original', parent_id: { id: 7, name: 'Seven' }, note: null }

test('a form save sends was with the values the read gave it, links as read and none as null', async () => {
  const { app, state, form, server } = await openForm({ record: original })
  try {
    form.setValue('name', 'Mine')
    form.setValue('parent_id', { id: 8, name: 'Eight' })
    form.setValue('note', 'Typed')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.writes()[0], ['write', { ids: [1], values: { name: 'Mine', parent_id: 8, note: 'Typed' }, was: { name: 'Original', parent_id: { id: 7, name: 'Seven' }, note: null } }])
  } finally {
    app.unmount()
  }
})

test('a 409 ChangedMeanwhile keeps the typed values and shows theirs, mine and who saved last', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    assert.equal(form.values.name, 'Mine', 'what was typed stays')
    assert.deepEqual(state.clash, {
      message: 'Somebody else saved this record since it was shown here.',
      by: { id: 2, name: 'Ada' },
      theirs: { name: 'Theirs' },
    })
    assert.deepEqual(state.clashFields, ['name'])
    assert.equal(state.dirty, true)
  } finally {
    app.unmount()
  }
})

test('whoever leaves a form with changes that clash stays on it, with what was typed', async () => {
  const { app, state, form } = await openForm({ record: original, clash: { theirs: { name: 'Theirs' }, by: null } })
  try {
    form.setValue('name', 'Mine')
    assert.equal(await globalThis.__form.leave(), false)
    assert.ok(state.clash)
    assert.equal(form.values.name, 'Mine')
  } finally {
    app.unmount()
  }
})

test('Keep mine clears the field and the next save sends was as theirs, so a third save is still caught', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.keepMine('name')
    assert.equal(state.clash, null)
    assert.equal(form.values.name, 'Mine', 'mine is kept')
    assert.equal(state.dirty, true)
    assert.equal(await state.save(), true)
    assert.deepEqual(server.writes()[1], ['write', { ids: [1], values: { name: 'Mine' }, was: { name: 'Theirs' } }])
    assert.equal(server.table.get(1).name, 'Mine')
    assert.equal(state.dirty, false)
  } finally {
    app.unmount()
  }
})

test('after Keep mine a third save is still caught when somebody changes that field again', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.keepMine('name')
    server.clashNext({ name: 'Changed by a third person' }, { id: 3, name: 'Grace' })
    assert.equal(await state.save(), undefined)
    assert.deepEqual(server.writes()[1], ['write', { ids: [1], values: { name: 'Mine' }, was: { name: 'Theirs' } }])
    assert.equal(form.values.name, 'Mine')
    assert.equal(state.clash.theirs.name, 'Changed by a third person')
    assert.equal(state.clash.by.name, 'Grace')
  } finally {
    app.unmount()
  }
})

test('Take theirs puts their value in the field and it is no longer changed', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.takeTheirs('name')
    assert.equal(state.clash, null)
    assert.equal(form.values.name, 'Theirs')
    assert.equal(state.dirty, false, 'the field is no longer changed')
    assert.equal(server.writes().length, 1, 'nothing more is saved')
  } finally {
    app.unmount()
  }
})

test('Keep all mine and Take all theirs settle every clashing field at once', async () => {
  const clash = { theirs: { name: 'Theirs', note: 'Their note' }, by: { id: 2, name: 'Ada' } }
  const kept = await openForm({ record: original, clash })
  try {
    kept.form.setValue('name', 'Mine')
    kept.form.setValue('note', 'My note')
    await kept.state.save()
    assert.deepEqual(kept.state.clashFields, ['name', 'note'])
    kept.state.keepAllMine()
    assert.equal(kept.state.clash, null)
    assert.equal(kept.state.dirty, true)
    assert.equal(await kept.state.save(), true)
    assert.deepEqual(kept.server.writes()[1], ['write', { ids: [1], values: { name: 'Mine', note: 'My note' }, was: { name: 'Theirs', note: 'Their note' } }])
  } finally {
    kept.app.unmount()
  }
  const taken = await openForm({ record: original, clash })
  try {
    taken.form.setValue('name', 'Mine')
    taken.form.setValue('note', 'My note')
    await taken.state.save()
    taken.state.takeAllTheirs()
    assert.equal(taken.state.clash, null)
    assert.equal(taken.form.values.name, 'Theirs')
    assert.equal(taken.form.values.note, 'Their note')
    assert.equal(taken.state.dirty, false)
    assert.equal(taken.server.writes().length, 1)
  } finally {
    taken.app.unmount()
  }
})

test('the clash panel sits in the form like the newer note and names both sides and both choices', () => {
  const source = sourceOf(componentFile)
  assert.match(source, /<transition name="news"><div v-if="clash && !missing" class="clash newer" role="alert">/u)
  assert.match(source, /: clash\.message \}\}/u)
  assert.match(source, /t\('\{0\} saved this record since it was shown here\.', clash\.by\.name\)/u)
  assert.match(source, /t\('Theirs'\)[\s\S]*?<field-value :field="screens\.fields\[name\]" :value="clash\.theirs\[name\]" :record="clash\.theirs"><\/field-value>/u)
  assert.match(source, /t\('Mine'\)[\s\S]*?<field-value :field="screens\.fields\[name\]" :value="form\.values\[name\]" :record="form\.values"><\/field-value>/u)
  for (const [handler, label] of [['keepMine(name)', 'Keep mine'], ['takeTheirs(name)', 'Take theirs'], ['keepAllMine', 'Keep mine for all'], ['takeAllTheirs', 'Take theirs for all']]) {
    assert.ok(source.includes(`@click="${handler}">{{ t('${label}') }}</button>`), `${label} has its button`)
  }
  const css = read('../src/server/live.css')
  assert.match(css, /\.newer\.clash \{\s*display: grid;/u)
  assert.match(css, /\.clash-field \{\s*display: flex;/u)
})

test('the clash panel is drawn with the field it names, and drawing the form says nothing is missing', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, drawingWentWrong } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    await nextTick()
    assert.ok(state.clash)
    assert.deepEqual(drawingWentWrong(), [])
  } finally {
    app.unmount()
  }
})

test('the bar of a phone holds two buttons of the header, the rest and New are in the menu, and unsaved changes give way to Save alone', async () => {
  const header = '<header><button name="one" string="One" type="object"/><button name="gone" string="Gone" type="object" invisible="name == \'Original\'"/><button name="two" string="Two" type="object"/><button name="three" string="Three" type="object"/><field name="note"/></header>'
  const { app, state, form, drawingWentWrong } = await openForm({ record: original, form: parseXml(`<form>${header}<field name="name"/></form>`) })
  const held = () => [state.inBar.map((node) => node.attrs.name), state.overflow[0].buttons.map((one) => one.label)]
  try {
    assert.deepEqual(held(), [['one', 'two'], ['Three']], 'a hidden button is in neither')
    assert.equal(state.unsaved, false)
    form.setValue('name', 'Mine')
    assert.deepEqual(held(), [[], ['One', 'Gone', 'Two', 'Three']])
    assert.equal(state.unsaved, true)
    assert.deepEqual(drawingWentWrong(), [])
  } finally {
    app.unmount()
  }
})

test('a new record is the filled button of a computer, and on a phone a quiet one: there the filled one is for this record', () => {
  assert.match(sourceOf(componentFile), /<button v-else-if="mayAdd" class="btn" type="button" :class="\{ primary: !device\.phone \}"/u)
})

test('somebody else\'s save is offered to a form, one of the person\'s own shows at once unless they are typing', async (own) => {
  const { app, state, form, server } = await openForm({ record: original })
  own.after(() => app.unmount())
  const { reload, options } = globalThis.__form.follows
  assert.deepEqual([options.open(), options.skip()], [{ model: 'm', id: 1 }, false])
  const savedNow = (changes, more = {}) => {
    const before = { records: [{ ...original, write_uid: { id: 1, name: 'Me' } }] }
    server.table.set(1, { ...original, ...changes })
    options.news([{ model: 'm', action: 'read', before, answer: { records: [{ ...before.records[0], ...changes }] }, mine: false, ...more }])
    return waitUntil(() => !form.busy, 'the form to be read')
  }
  await savedNow({ name: 'Theirs', write_uid: { id: 2, name: 'Ada' } })
  assert.deepEqual([state.newer, form.values.name], [{ who: 'Ada' }, 'Original'])
  await reload(true)
  assert.deepEqual([state.newer, form.values.name], [null, 'Theirs'])
  await savedNow({ name: 'Mine' }, { mine: true })
  assert.deepEqual([state.newer, form.values.name], [null, 'Mine'])
  form.setValue('name', 'Being typed')
  await savedNow({ name: 'Mine as well' }, { mine: true })
  assert.deepEqual([state.newer, form.values.name], [null, 'Being typed'])
})
