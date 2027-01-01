// Unit tests of a save no answer came to: which answers say nothing of what became of it (api.js), and that the form sends such a
// save again by itself, with the same id, until one is answered or it has tried often enough (saving-once.js).
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { mountForm } from './form-screen.js'
import { doTimes, rememberValues, waitUntil } from './waiting.js'

const { api: fresh } = await import('../src/server/api.js?unstubbed')
const { modelsOfNewLines, savesOfForm } = await import('../src/forms/saving-once.js')
const { parseXml } = await import('../src/views/xml.js')

const putBack = rememberValues(globalThis, 'fetch', 'setTimeout')
afterEach(putBack)

// What a request ends with when `fetch` does this.
async function endOf(fetching, signal) {
  globalThis.fetch = fetching
  return fresh.model('m', 'create', {}, false, signal).then((got) => ({ got }), (problem) => problem)
}
const answering = (status, json) => async () => ({ ok: status >= 200 && status < 300, status, json })
const cut = async () => {
  throw new SyntaxError('Unexpected end of JSON input')
}
const failing = async () => {
  throw new TypeError('fetch failed')
}

test('a request no answer came to says so: none at all, one cut short, or that of what stands before the server', async () => {
  assert.equal((await endOf(failing)).unanswered, true)
  assert.equal((await endOf(answering(200, cut))).unanswered, true)
  await Promise.all([502, 503, 504].map(async (status) => {
    const problem = await endOf(answering(status, cut))
    assert.deepEqual([problem.status, problem.unanswered], [status, true])
  }))
  assert.equal((await endOf(answering(502, async () => ({ message: 'of another program' })))).unanswered, true)
})

test('an answer of Strata\'s is one, whatever it says, and so is a refusal of any other kind', async () => {
  const refusal = async () => ({ error: { message: 'busy', code: 'busy' } })
  const [first, ...others] = [503, 502, 504, 409, 422, 500]
  assert.equal((await endOf(answering(first, refusal))).message, 'busy')
  for (const problem of await Promise.all([first, ...others].map((status) => endOf(answering(status, refusal))))) {
    assert.equal(problem.unanswered, false)
  }
  assert.equal((await endOf(answering(500, cut))).unanswered, false)
  assert.equal((await endOf(answering(404, cut))).unanswered, false)
  assert.deepEqual(await endOf(answering(200, async () => ({ id: 5 }))), { got: { id: 5 } })
})

test('a request that was taken back is not one without an answer', async () => {
  const taken = new AbortController()
  taken.abort()
  const problem = await endOf(failing, taken.signal)
  assert.deepEqual([problem.code, problem.unanswered], ['overtaken', false])
  assert.equal((await endOf(answering(200, cut), taken.signal)).unanswered, false)
  assert.equal((await endOf(failing, new AbortController().signal)).unanswered, true)
})

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  tag_ids: { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 'tag' },
  line_ids: { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line' },
}
const form = parseXml('<form><field name="name"/><field name="line_ids"/></form>')
const unanswered = () => Object.assign(new Error('no answer'), { unanswered: true })
const refused = () => Object.assign(new Error('refused'), { unanswered: false })

const keptBefore = () => ({ id: 5, ok: true, kept_before: true })

// A server that ends each save with the next of `ends`, an error or an answer, null for one that goes well, and every later one well.
function serverOf(ends, { ids = true } = {}) {
  const calls = []
  let given = 0
  const model = async (of, action, body) => {
    calls.push([of, action, structuredClone(body)])
    if (action === 'new_id') {
      if (!ids) {
        throw refused()
      }
      given += 1
      return { id: `id ${given}` }
    }
    if (action === 'create' || action === 'write') {
      const end = (ends.shift() || (() => (action === 'create' ? { id: 5 } : { ok: true })))()
      if (end instanceof Error) {
        throw end
      }
      return end
    }
    if (action === 'read') {
      return { records: [{ id: 1, name: 'Old' }] }
    }
    return { values: {}, value: {}, warning: null }
  }
  return { calls, model, asked: (what) => calls.filter(([, action]) => action === what).map(([of, , body]) => [of, body]) }
}

// The form of a new record, or of record 1; `waits`: how long it waited before each further try, none of which takes time here.
async function openForm(server, recordId) {
  const may = { create: true, write: true, unlink: true }
  const opened = await mountForm({
    model: 'm',
    screens: { fields, form, may, actions: [], documents: [], printers: [] },
    recordId,
    action: null,
    trail: { action: 1, record: recordId || 'new', links: [], from: null },
    crumbs: [],
  }, server)
  const waits = []
  const busy = []
  globalThis.setTimeout = (then, wait) => {
    waits.push(wait)
    busy.push(opened.form.busy)
    return setImmediate(then)
  }
  return { ...opened, waits, busy }
}
const idsOf = (server) => server.asked('create').map(([, body]) => body.save_id)

test('a new record\'s form asks for an id as it opens, and sends a save again with it until one is answered', async () => {
  const server = serverOf([unanswered, unanswered])
  const { app, state, form: open, waits, busy } = await openForm(server)
  try {
    assert.deepEqual(server.asked('new_id'), [['m', {}]])
    open.setValue('name', 'New')
    assert.equal(await state.save(), true)
    const [first, ...again] = server.asked('create')
    assert.deepEqual(first, ['m', { values: { name: 'New' }, context: {}, save_id: 'id 1' }])
    assert.deepEqual(again, [first, first])
    assert.deepEqual(waits, [1000, 2000])
    assert.deepEqual(busy, [true, true], 'it shows that it is saving all the while')
    assert.deepEqual(globalThis.__form.notices, [])
    assert.equal(server.asked('new_id').length, 1)
  } finally {
    app.unmount()
  }
})

test('after the last try the error is shown, and pressing Save later brings the same id', async () => {
  const server = serverOf(Array(6).fill(unanswered))
  const { app, state, form: open, waits } = await openForm(server)
  try {
    open.setValue('name', 'New')
    assert.ok(!(await state.save()))
    assert.deepEqual(waits, [1000, 2000, 4000, 8000, 15_000])
    assert.deepEqual(globalThis.__form.notices, ['no answer'])
    assert.equal(open.busy, false)
    assert.equal(await state.save(), true)
    assert.deepEqual(idsOf(server), Array(7).fill('id 1'))
  } finally {
    app.unmount()
  }
})

test('a refusal is not sent again, and the save that follows it has the same id', async () => {
  const server = serverOf([refused, unanswered, refused])
  const { app, state, form: open, waits } = await openForm(server)
  try {
    open.setValue('name', 'New')
    assert.ok(!(await state.save()))
    assert.deepEqual(waits, [])
    assert.ok(!(await state.save()))
    assert.deepEqual(waits, [1000])
    assert.equal(await state.save(), true)
    assert.deepEqual(idsOf(server), Array(4).fill('id 1'))
    assert.deepEqual(globalThis.__form.notices, ['refused', 'refused'])
  } finally {
    app.unmount()
  }
})

test('without an id the save goes as it is and is sent once; the next one asks for an id again', async () => {
  const server = serverOf([unanswered], { ids: false })
  const { app, state, form: open, waits } = await openForm(server)
  try {
    open.setValue('name', 'New')
    assert.ok(!(await state.save()))
    assert.deepEqual(server.asked('create'), [['m', { values: { name: 'New' }, context: {} }]])
    assert.deepEqual(waits, [])
    assert.equal(server.asked('new_id').length, 2, 'as the form opened, and as it was saved')
    assert.equal(await state.save(), true)
    assert.equal(server.asked('new_id').length, 3)
  } finally {
    app.unmount()
  }
})

test('a changed record is sent again saying so, without an id, and the next save says nothing of it', async () => {
  const server = serverOf([unanswered])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    open.setValue('name', 'New')
    assert.equal(await state.save(), true)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('new_id'), [])
    assert.deepEqual(server.asked('write').map(([, body]) => body), [
      { ids: [1], values: { name: 'New' }, was: { name: 'Old' } },
      { ids: [1], values: { name: 'New' }, was: { name: 'Old' }, again: true },
      { ids: [1], values: { name: 'Newer' }, was: { name: 'Old' } },
    ])
  } finally {
    app.unmount()
  }
})

test('new lines of a record that is there bring an id of their model, asked for as it is saved, and a new one each time', async () => {
  const server = serverOf([unanswered])
  const waits = []
  globalThis.setTimeout = (then, wait) => {
    waits.push(wait)
    return setImmediate(then)
  }
  globalThis.__form = { model: server.model }
  const saves = savesOfForm()
  await doTimes(2, () => saves.send('m', 'write', { ids: [1] }, ['line']))
  await saves.send('m', 'write', { ids: [1] }, [])
  assert.deepEqual(server.asked('new_id'), [['line', {}], ['line', {}]])
  assert.deepEqual(server.asked('write').map(([, body]) => body), [
    { ids: [1], save_id: { model: 'line', id: 'id 1' } },
    { ids: [1], save_id: { model: 'line', id: 'id 1' }, again: true },
    { ids: [1], save_id: { model: 'line', id: 'id 2' } },
    { ids: [1] },
  ])
  assert.deepEqual(waits, [1000])
})

test('a save no answer came to keeps its id while it still makes a line of that model, and until it is given up', async () => {
  const server = serverOf([refused, refused, refused])
  globalThis.__form = { model: server.model }
  const saves = savesOfForm()
  const idAfter = async (made) => {
    await saves.send('m', 'write', { ids: [1] }, made).catch(() => null)
    return server.asked('write').at(-1)[1].save_id
  }
  assert.deepEqual(await idAfter(['line']), { model: 'line', id: 'id 1' })
  assert.deepEqual(await idAfter(['note', 'line']), { model: 'line', id: 'id 1' }, 'another list has a new line as well')
  assert.deepEqual(await idAfter(['note']), { model: 'note', id: 'id 2' })
  saves.forget()
  assert.deepEqual(await idAfter(['note']), { model: 'note', id: 'id 3' })
})

test('once what was typed is discarded, the next save is another one', async () => {
  const server = serverOf(Array(6).fill(unanswered))
  const { app, state, form: open } = await openForm(server, 1)
  try {
    open.setValue('name', 'New')
    assert.ok(!(await state.save()))
    assert.equal(server.asked('write').at(-1)[1].again, true)
    await state.discard()
    open.setValue('name', 'Another')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('write').at(-1)[1], { ids: [1], values: { name: 'Another' }, was: { name: 'Old' } })
  } finally {
    app.unmount()
  }
})

const SIX = Array(6).fill(unanswered) // one save and all its further tries
// The person has typed new lines with these names.
function typeLines(open, names) {
  open.lineFields.line_ids = { name: fields.name }
  open.lines.line_ids = names.map((name) => ({ key: name, id: 0, values: { name }, original: {}, removed: false }))
}

test('a save that was kept before counts as any other where the form has the same values still', async () => {
  const server = serverOf([...SIX, keptBefore])
  const { app, state, form: open, pushed } = await openForm(server)
  try {
    open.setValue('name', 'New')
    await state.save()
    assert.equal(await state.save(), true)
    assert.equal(state.earlier, null)
    assert.equal(pushed.length, 1, 'on to the record')
  } finally {
    app.unmount()
  }
  const changing = serverOf([unanswered, keptBefore])
  const changed = await openForm(changing, 1)
  try {
    typeLines(changed.form, ['one'])
    assert.equal(await changed.state.save(), true)
    assert.deepEqual(changing.asked('write').map(([, body]) => [body.values, body.save_id]), Array(2).fill([{ line_ids: [[0, 0, { name: 'one' }]] }, { model: 'line', id: 'id 1' }]))
    assert.equal(changed.state.earlier, null)
    assert.deepEqual(changed.form.lines, {}, 'read again')
  } finally {
    changed.app.unmount()
  }
})

test('what was typed after a save that was kept stays in the form, which says so and sends it no more: a new record', async () => {
  const server = serverOf([...SIX, keptBefore])
  const { app, state, form: open, pushed, drawingWentWrong } = await openForm(server)
  try {
    open.setValue('name', 'New')
    await state.save()
    open.setValue('name', 'Newer')
    const sent = server.asked('create').length
    assert.equal(await state.save(), undefined, 'no refusal that puts a value back')
    assert.equal(server.asked('create').length, sent + 1)
    assert.equal(open.values.name, 'Newer')
    assert.equal(state.dirty, true)
    assert.equal(state.earlier.id, 5)
    assert.deepEqual(state.placeOfEarlier(), { name: 'action', params: { action: '1', trail: ['5'] }, query: {} })
    assert.deepEqual(drawingWentWrong(), [])
    assert.equal(await state.save(), undefined)
    assert.equal(await globalThis.__form.leave(), false, 'leaving would lose it')
    assert.equal(server.asked('create').length, sent + 1)
    assert.deepEqual([pushed, globalThis.__form.notices], [[], ['no answer']])
    await state.discard()
    assert.equal(await globalThis.__form.leave(), true)
  } finally {
    app.unmount()
  }
})

test('what was typed after a save that was kept stays in the form, which says so and sends it no more: new lines', async () => {
  const server = serverOf([...SIX, keptBefore])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    typeLines(open, ['one'])
    await state.save()
    typeLines(open, ['one', 'two'])
    const sent = server.asked('write').length
    assert.equal(await state.save(), undefined)
    assert.deepEqual(open.lines.line_ids.map(({ values }) => values.name), ['one', 'two'])
    assert.deepEqual(state.placeOfEarlier(), { name: 'action', params: { action: '1', trail: ['1'] }, query: {} })
    assert.equal(await state.save(), undefined)
    assert.equal(server.asked('write').length, sent + 1)
    await state.discard()
    assert.equal(state.earlier, null)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), true, 'a save of its own')
  } finally {
    app.unmount()
  }
})

test('once other values were sent, going back to the first ones does not count as kept: which were is not known', async () => {
  const server = serverOf([...SIX, ...SIX, keptBefore])
  const { app, state, form: open } = await openForm(server)
  try {
    open.setValue('name', 'New')
    await state.save()
    open.setValue('name', 'Newer')
    await state.save()
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    assert.ok(state.earlier)
  } finally {
    app.unmount()
  }
})

test('a record whose save the server failed at may have been kept: what was typed since stays as well', async () => {
  const server = serverOf([() => Object.assign(new Error('failed'), { status: 500, unanswered: false }), keptBefore])
  const { app, state, form: open, waits } = await openForm(server)
  try {
    open.setValue('name', 'New')
    await state.save()
    assert.deepEqual(waits, [], 'an answer: not sent again by itself')
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), undefined)
    assert.ok(state.earlier)
  } finally {
    app.unmount()
  }
})

test('a field put back to what it was, after a save no answer came to, is sent as a change', async () => {
  const server = serverOf([...SIX])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    open.setValue('name', 'New')
    open.setValue('name', 'Old')
    assert.equal(state.dirty, false)
    open.setValue('name', 'New')
    await state.save()
    open.setValue('name', 'Old')
    assert.equal(state.dirty, true)
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('write').at(-1)[1], { ids: [1], values: { name: 'Old' }, was: { name: 'Old' }, again: true })
    assert.equal(state.dirty, false)
  } finally {
    app.unmount()
  }
})

// The saves of a form by themselves, whose every wait is over at once.
function savesAlone(server) {
  globalThis.setTimeout = (then) => setImmediate(then)
  globalThis.__form = { model: server.model }
  return savesOfForm()
}

test('a save whose new lines were taken out since still asks by their id whether it was kept, whatever else it makes', async () => {
  const askedAfter = async (made) => {
    const server = serverOf([...SIX, keptBefore])
    const saves = savesAlone(server)
    await assert.rejects(saves.send('m', 'write', { values: { line_ids: [[0, 0, {}]], name: 'New' } }, ['line', 'note']), { unanswered: true })
    await assert.rejects(saves.send('m', 'write', { values: { name: 'New' } }, made), { kept: keptBefore() })
    return server.asked('write').at(-1)[1]
  }
  const body = { values: { name: 'New' }, save_id: { model: 'line', id: 'id 1' }, again: true }
  assert.deepEqual([await askedAfter([]), await askedAfter(['note'])], [body, body])
})

test('an id that came with one save\'s values alone speaks for them, whatever was sent before it', async () => {
  const server = serverOf([...SIX, unanswered, keptBefore])
  const saves = savesAlone(server)
  await assert.rejects(saves.send('m', 'write', { values: { name: 'New' } }, []), { unanswered: true })
  const values = { name: 'New', line_ids: [[0, 0, {}]] }
  assert.deepEqual(await saves.send('m', 'write', { values }, ['line']), keptBefore())
  assert.deepEqual(server.asked('write').at(-1)[1], { values, save_id: { model: 'line', id: 'id 1' }, again: true })
})

test('the models of a save\'s new lines are found among its lists of lines alone', () => {
  const made = [0, 0, { name: 'x' }]
  assert.deepEqual(modelsOfNewLines({ name: 'x' }, fields), [])
  assert.deepEqual(modelsOfNewLines({ line_ids: [[1, 4, { name: 'x' }], [2, 5]] }, fields), [])
  assert.deepEqual(modelsOfNewLines({ line_ids: [[2, 5], made] }, fields), ['line'])
  assert.deepEqual(modelsOfNewLines({ tag_ids: [7] }, fields), [])
})

// Begins a save no answer comes to, and holds its next try back until `goOn` is called.
async function heldBack(server, opened) {
  let goOn = null
  globalThis.setTimeout = (then) => {
    goOn = then
  }
  opened.form.setValue('name', 'New')
  const saving = opened.state.save()
  await waitUntil(() => goOn, 'the save to wait for its next try')
  return { saving, goOn }
}

test('a second press while a save is to be sent again waits for that one', async () => {
  const server = serverOf([unanswered])
  const opened = await openForm(server)
  try {
    const { saving, goOn } = await heldBack(server, opened)
    const second = opened.state.save()
    goOn()
    assert.deepEqual(await Promise.all([saving, second]), [true, true])
    assert.equal(server.asked('create').length, 2)
    assert.deepEqual(server.asked('write'), [])
  } finally {
    opened.app.unmount()
  }
})

test('a form that is gone sends nothing again, and leads nowhere', async () => {
  const server = serverOf([unanswered])
  const opened = await openForm(server)
  const { saving, goOn } = await heldBack(server, opened)
  opened.app.unmount()
  goOn()
  assert.ok(!(await saving))
  assert.equal(server.asked('create').length, 1)
  assert.deepEqual(opened.pushed, [])
})
