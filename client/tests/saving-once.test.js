// Unit tests of a save no answer came to: which answers say nothing of what became of it (api.js), and that the form sends such a
// save again by itself, with the same id, until one is answered or it has tried often enough (saving-once.js).
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { inTurn } from '../src/shared/in-turn.js'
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
// What the server says where its connection to the database broke.
const LOST = async () => ({ error: { message: 'the connection to the database was lost: whether this was done is not known', name: 'connection_lost' } })

test('a request no answer came to says so: none at all, one cut short, or that of what stands before the server', async () => {
  assert.equal((await endOf(failing)).unanswered, true)
  assert.equal((await endOf(answering(200, cut))).unanswered, true)
  await Promise.all([500, 502, 503, 504, 520, 522, 524, 525, 530].map(async (status) => {
    const problem = await endOf(answering(status, cut))
    assert.deepEqual([problem.status, problem.unanswered], [status, true])
  }))
  assert.equal((await endOf(answering(502, async () => ({ message: 'of another program' })))).unanswered, true)
})

test('an answer of Strata\'s is one, unless it says that there is none now (503), and so is a refusal of any other kind', async () => {
  const refusal = async () => ({ error: { message: 'busy', code: 'busy' } })
  const statuses = [503, 502, 504, 507, 522, 409, 422, 500]
  const ends = await Promise.all(statuses.map((status) => endOf(answering(status, refusal))))
  assert.deepEqual(ends.map(({ status, message, unanswered: none }) => [status, message, none]), statuses.map((status) => [status, 'busy', status === 503]))
  assert.equal((await endOf(answering(404, cut))).unanswered, false)
  assert.equal((await endOf(answering(499, cut))).unanswered, false)
  assert.deepEqual(await endOf(answering(200, async () => ({ id: 5 }))), { got: { id: 5 } })
  const lost = await endOf(answering(500, LOST))
  assert.deepEqual([lost.status, lost.kind, lost.unanswered], [500, 'connection_lost', true], 'nor does the server know whether it was done')
})

test('the api sends nothing again by itself, neither an import nor a method nor any other question, whatever became of it', async () => {
  const asks = Object.entries(fresh).filter(([name]) => name !== 'bodyOf')
  assert.ok(['call', 'model', 'sheets', 'together'].every((name) => asks.some(([one]) => one === name)))
  const ends = [answering(500, LOST), answering(503, LOST), answering(502, cut), failing]
  const waits = []
  globalThis.setTimeout = (_then, wait) => waits.push(wait)
  await inTurn(ends, (end) => inTurn(asks, async ([name, ask]) => {
    let sent = 0
    globalThis.fetch = (...request) => {
      sent += 1
      return end(...request)
    }
    await assert.rejects(ask(...(name === 'together' ? [[['m', 'import', {}]]] : ['m', 'import', {}])), { unanswered: true }, name)
    assert.equal(sent, 1, name)
  }))
  assert.deepEqual(waits, [])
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
const refused = () => Object.assign(new Error('refused'), { status: 422, unanswered: false })

const keptBefore = () => ({ id: 5, kept_before: true })
const keptLines = () => ({ ok: true, kept_before: true, kept_models: ['line'] })

// A server that ends each save with the next of `ends`, an error or an answer, null for one that goes well, and every later one well;
// and so each reading with the next of its `reads`. `noIds`: why it gives no id for a save.
function serverOf(ends, { noIds = null } = {}) {
  const reads = []
  const calls = []
  let given = 0
  const model = async (of, action, body) => {
    calls.push([of, action, structuredClone(body)])
    if (action === 'new_id') {
      const problem = noIds?.()
      if (problem) {
        throw problem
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
      const end = reads.shift()
      if (end) {
        throw end()
      }
      return { records: [{ id: body.ids[0], name: 'Old' }] }
    }
    return { values: {}, value: {}, warning: null }
  }
  return { calls, model, reads, asked: (what) => calls.filter(([, action]) => action === what).map(([of, , body]) => [of, body]) }
}

// The form of a new record, or of record 1; `waits`: how long it waited before each further try, none of which takes time here.
async function openForm(server, recordId, inWindow = false) {
  const may = { create: true, write: true, unlink: true }
  const opened = await mountForm({
    model: 'm',
    screens: { fields, form, may, actions: [], documents: [], printers: [] },
    recordId,
    action: null,
    trail: { action: 1, record: recordId || 'new', links: [], from: null },
    crumbs: [],
    inWindow,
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
  const server = serverOf([unanswered], { noIds: () => Object.assign(refused(), { status: 403 }) })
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
  const save = async (made) => {
    await saves.send('m', 'write', { values: {} }, made)
    saves.forget() // as the form does once it was read again
  }
  await doTimes(2, () => save(['line']))
  await save([])
  assert.deepEqual(server.asked('new_id'), [['line', {}], ['line', {}]])
  assert.deepEqual(server.asked('write').map(([, body]) => body), [
    { values: {}, save_id: [{ model: 'line', id: 'id 1' }] },
    { values: {}, save_id: [{ model: 'line', id: 'id 1' }], again: true },
    { values: {}, save_id: [{ model: 'line', id: 'id 2' }] },
    { values: {} },
  ])
  assert.deepEqual(waits, [1000])
})

test('a save that was refused was not kept: the next one brings the ids of what it makes alone, the same for each model', async () => {
  const server = serverOf(Array(5).fill(refused))
  globalThis.__form = { model: server.model }
  const saves = savesOfForm()
  const idAfter = async (made) => {
    await saves.send('m', 'write', { values: {} }, made).catch(() => null)
    return server.asked('write').at(-1)[1].save_id
  }
  const both = [{ model: 'line', id: 'id 1' }, { model: 'note', id: 'id 2' }]
  assert.deepEqual(await idAfter(['line']), [both[0]])
  assert.deepEqual(await idAfter(['note', 'line']), both)
  assert.deepEqual(await idAfter(['note']), [both[1]])
  assert.equal(await idAfter([]), undefined)
  saves.forget()
  assert.deepEqual(await idAfter(['note']), [{ model: 'note', id: 'id 3' }])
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
const namesOfLines = (open) => open.lines.line_ids.map(({ values }) => values.name)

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
  const changing = serverOf([...SIX, keptLines])
  const changed = await openForm(changing, 1)
  try {
    changed.form.setValue('name', 'New')
    changed.form.setValue('name', 'Old') // put back before anything was sent: no value of the save
    typeLines(changed.form, ['one'])
    await changed.state.save()
    assert.equal(await changed.state.save(), true)
    assert.deepEqual(changing.asked('write').map(([, body]) => [body.values, body.save_id]), Array(7).fill([{ line_ids: [[0, 0, { name: 'one' }]] }, [{ model: 'line', id: 'id 1' }]]))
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
  const server = serverOf([...SIX, keptLines])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    typeLines(open, ['one'])
    await state.save()
    typeLines(open, ['one', 'two'])
    const sent = server.asked('write').length
    assert.equal(await state.save(), undefined)
    assert.deepEqual(namesOfLines(open), ['one', 'two'])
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

test('a press that is a whole change is told of a refusal, which puts its value back, and not of a save that may have been kept', async () => {
  const server = serverOf([refused, () => Object.assign(refused(), { status: 500 })])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    open.setValue('name', 'New')
    assert.equal(await open.settle('name'), false)
    assert.equal(await open.settle('name'), undefined)
    assert.equal(state.dirty, true)
    assert.equal(await open.settle('name'), true)
    assert.deepEqual(server.asked('write').map(([, body]) => [body.values.name, body.again]), [['New', undefined], ['New', undefined], ['New', true]])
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

test('a save whose new lines were taken out since still asks by their ids whether it was kept, beside that of what it makes', async () => {
  const askedAfter = async (made) => {
    const server = serverOf([...SIX, keptLines])
    const saves = savesAlone(server)
    await assert.rejects(saves.send('m', 'write', { values: { line_ids: [[0, 0, {}]], name: 'New' } }, ['line', 'note']), { unanswered: true })
    await assert.rejects(saves.send('m', 'write', { values: { name: 'New' } }, made), { kept: keptLines() })
    return server.asked('write').at(-1)[1]
  }
  const body = { values: { name: 'New' }, save_id: [{ model: 'line', id: 'id 1' }, { model: 'note', id: 'id 2' }], again: true }
  assert.deepEqual(await askedAfter([]), body)
  assert.deepEqual(await askedAfter(['note']), body)
  assert.deepEqual(await askedAfter(['task']), { ...body, save_id: [...body.save_id, { model: 'task', id: 'id 3' }] })
})

test('a save asks at once for an id of every model it makes lines of, for each of them once', async () => {
  const server = serverOf([...SIX])
  const answers = []
  const saves = savesAlone({
    model: async (...asked) => {
      const answer = await server.model(...asked)
      if (asked[1] === 'new_id') {
        await new Promise((done) => {
          answers.push(done)
        })
      }
      return answer
    },
  })
  const made = ['line', 'note', 'line'] // two lists of one model
  const save = () => saves.send('m', 'write', { values: {} }, made)
  const first = assert.rejects(save(), { unanswered: true })
  await waitUntil(() => answers.length === 2, 'both ids to be asked for while neither is there')
  answers.forEach((done) => done())
  await first
  await save()
  assert.deepEqual(server.asked('new_id'), [['line', {}], ['note', {}]])
  const ids = [{ model: 'line', id: 'id 1' }, { model: 'note', id: 'id 2' }]
  assert.deepEqual(server.asked('write').map(([, body]) => body.save_id), Array(7).fill(ids))
})

test('where one of several ids cannot be had at the moment nothing is sent; where one is refused the save goes once, with the others', async () => {
  const denied = Object.assign(refused(), { status: 403 })
  const given = [null, unanswered(), denied, unanswered(), null, denied]
  const server = serverOf([unanswered], { noIds: () => given.shift() })
  const saves = savesAlone(server)
  const save = () => saves.send('m', 'write', { values: {} }, ['line', 'note'])
  await doTimes(2, async () => {
    await assert.rejects(save(), { unanswered: true })
    assert.deepEqual(server.asked('write'), [])
    saves.forget()
  })
  await assert.rejects(save(), { unanswered: true })
  assert.deepEqual(server.asked('write'), [['m', { values: {}, save_id: [{ model: 'line', id: 'id 2' }] }]])
})

test('a save the server answered with any status of 500 and above may have been kept: its ids go along with the next one, of other lines too', async () => {
  const withWords = (status) => () => Object.assign(new Error('of the server'), { status, unanswered: false })
  await inTurn([500, 502, 504, 507], async (status) => {
    const server = serverOf([withWords(status), keptLines])
    const saves = savesAlone(server)
    await assert.rejects(saves.send('m', 'write', { values: { name: 'New' } }, ['line']), { status })
    assert.equal(server.asked('write').length, 1, 'an answer: not sent again by itself')
    await assert.rejects(saves.send('m', 'write', { values: { name: 'Newer' } }, ['note']), { kept: keptLines() })
    const ids = [{ model: 'line', id: 'id 1' }, { model: 'note', id: 'id 2' }]
    assert.deepEqual(server.asked('write').at(-1)[1], { values: { name: 'Newer' }, save_id: ids, again: true })
  })
})

// The saves of a form whose writes are answered with these statuses, each saying `json`, and every later one well.
function savesAnswered(server, statuses, json) {
  globalThis.fetch = async (path, { body }) => {
    const [, action] = path.match(/\/([^/]+)$/u)
    const status = action === 'write' ? statuses.shift() || 200 : 200
    const answer = await server.model('m', action, JSON.parse(body))
    return { ok: status === 200, status, json: status === 200 ? async () => answer : json }
  }
  return savesAlone(fresh)
}

test('a server that says it cannot answer now (503), or lost the database (500), is sent the save again, five times at the most; one that failed (500) is not', async () => {
  const message = 'try again in a moment'
  const sentTo = async (statuses, end, json = async () => ({ error: { message } })) => {
    const server = serverOf([])
    await end(savesAnswered(server, statuses, json).send('m', 'write', { values: {} }, ['line']))
    return server.asked('write').map(([, body]) => [body.save_id[0].id, body.again])
  }
  const kept = async (sent) => assert.deepEqual(await sent, { ok: true })
  const told = (status, words = message) => (sent) => assert.rejects(sent, { status, message: words })
  const times = (count) => [['id 1', undefined], ...Array(count).fill(['id 1', true])]
  assert.deepEqual(await sentTo([503], kept), times(1))
  assert.deepEqual(await sentTo(Array(5).fill(503), kept), times(5))
  assert.deepEqual(await sentTo(Array(6).fill(503), told(503)), times(5))
  assert.deepEqual(await sentTo([500], told(500)), times(0))
  assert.deepEqual(await sentTo([500], kept, LOST), times(1))
  assert.deepEqual(await sentTo(Array(6).fill(500), told(500, (await LOST()).error.message), LOST), times(5))
})

test('a button whose method may have been carried out is not pressed again by itself: what it saved before is, and the person is told', async () => {
  const server = serverOf([unanswered])
  const pressed = []
  const answer = server.model
  const model = async (of, action, body) => {
    if (!action.startsWith('call/')) {
      return answer(of, action, body)
    }
    pressed.push(action)
    throw unanswered()
  }
  const { app, form: open } = await openForm({ model }, 1)
  try {
    open.setValue('name', 'New')
    await open.press({ tag: 'button', attrs: { name: 'action_post', type: 'object' } })
    assert.equal(server.asked('write').length, 2)
    assert.deepEqual(pressed, ['call/action_post'])
    assert.deepEqual(globalThis.__form.notices, ['no answer'])
  } finally {
    app.unmount()
  }
})

test('a page of what stands before the server, with a status of its own, is no answer: the save is sent again by itself', async () => {
  const server = serverOf([])
  const saves = savesAnswered(server, [522, 530], cut)
  assert.deepEqual(await saves.send('m', 'write', { values: {} }, ['line']), { ok: true })
  assert.equal(server.asked('new_id').length, 1)
  assert.deepEqual(server.asked('write').map(([, body]) => [body.save_id[0].id, body.again]), [['id 1', undefined], ['id 1', true], ['id 1', true]])
})

test('an id that came with one save\'s values alone speaks for them, whatever was sent before it', async () => {
  const server = serverOf([...SIX, unanswered, keptLines])
  const saves = savesAlone(server)
  await assert.rejects(saves.send('m', 'write', { values: { name: 'New' } }, []), { unanswered: true })
  const values = { name: 'New', line_ids: [[0, 0, {}]] }
  assert.deepEqual(await saves.send('m', 'write', { values }, ['line']), keptLines())
  assert.deepEqual(server.asked('write').at(-1)[1], { values, save_id: [{ model: 'line', id: 'id 1' }], again: true })
})

// A server that keeps saves as Strata does, by their ids, each save making one line of a model: { model: what the line says }. `ends`
// says of each time it is asked whether what was asked is lost ('lost') or only its answer ('cut'); later ones are answered.
// `arriveLate`: all that was asked comes once more, in its order, and what is answered then.
function keepingServer(ends) {
  const there = new Set()
  const saved = []
  const asked = []
  let given = 0
  const answerTo = ({ values, save_id: named }) => {
    const found = named.filter(({ id }) => there.has(id))
    if (found.length) {
      return { ok: true, kept_before: true, kept_models: found.map((one) => one.model) }
    }
    saved.push(...Object.values(values))
    named.filter((one) => Object.hasOwn(values, one.model)).forEach((one) => there.add(one.id))
    return { ok: true }
  }
  const model = async (_of, action, body) => {
    if (action === 'new_id') {
      given += 1
      return { id: given }
    }
    const end = ends.shift()
    asked.push(body)
    const answer = end === 'lost' ? null : answerTo(body)
    if (end) {
      throw unanswered()
    }
    return answer
  }
  return { model, saved, arriveLate: () => asked.map(answerTo) }
}

test('a save that arrives after a later one which makes some of the same lines makes none of them twice', async () => {
  const server = keepingServer(Array(6).fill('lost'))
  const saves = savesAlone(server)
  await assert.rejects(saves.send('m', 'write', { values: { line: 'x', note: 'y' } }, ['line', 'note']), { unanswered: true })
  assert.deepEqual(await saves.send('m', 'write', { values: { note: 'y' } }, ['note']), { ok: true })
  assert.deepEqual(server.arriveLate().map((one) => one.kept_models), Array(7).fill(['note']))
  assert.deepEqual(server.saved, ['y'])
})

// What becomes of a save and its five further tries: all are lost, the first is kept, or a later one is.
const FATES = [Array(6).fill('lost'), Array(6).fill('cut'), ['lost', 'lost', 'cut', 'lost', 'cut', 'cut']]

test('of three saves with other lines each time, whatever becomes of each, one is kept, once, and the page knows whether it was the last', async () => {
  const every = [['line', 'note', 'task'], ['line', 'note', 'line']].flatMap((models) => FATES.flatMap((one) => FATES.flatMap((two) => FATES.map((three) => ({ models, ends: [one, two, three] })))))
  await inTurn(every, async ({ models, ends }) => {
    const server = keepingServer(ends.flat())
    const saves = savesAlone(server)
    const save = (at) => saves.send('m', 'write', { values: { [models[at]]: at } }, [models[at]])
    await doTimes(3, (at) => assert.rejects(save(at), { unanswered: true }))
    const keptAt = ends.findIndex((one) => one.includes('cut'))
    const pressed = await save(2).then(() => 'goes on', (problem) => (problem.kept ? 'is told' : problem.message))
    assert.deepEqual(server.saved, [keptAt < 0 ? 2 : keptAt], 'each line once, and those of one save alone')
    // Where the same model came again, its id speaks for two saves: the person is told then also where it was the last one.
    const isKnown = keptAt < 0 || (keptAt === 2 && models[2] === 'task')
    assert.equal(pressed, isKnown ? 'goes on' : 'is told')
  })
})

test('the ids of all saves that may have been kept go along, one for each model, and the same model keeps its own', async () => {
  const server = serverOf(Array(24).fill(unanswered))
  const saves = savesAlone(server)
  await inTurn(['line', 'note', 'task', 'line'], (one) => assert.rejects(saves.send('m', 'write', { values: {} }, [one]), { unanswered: true }))
  const ids = ['line', 'note', 'task'].map((one, at) => ({ model: one, id: `id ${at + 1}` }))
  const sent = server.asked('write').map(([, body]) => body.save_id)
  assert.deepEqual([0, 5, 6, 12, 18, 23].map((at) => sent[at]), [ids.slice(0, 1), ids.slice(0, 1), ids.slice(0, 2), ids, ids, ids])
})

test('where no answer came to the question for an id, or the server was busy or failed, nothing is sent: pressing Save asks again', async () => {
  const noIds = [unanswered(), ...[429, 500, 503].map((status) => Object.assign(refused(), { status }))]
  const server = serverOf([], { noIds: () => noIds.shift() })
  const saves = savesAlone(server)
  const save = () => saves.send('m', 'write', { values: {} }, ['line'])
  await inTurn([...noIds], (problem) => assert.rejects(save(), problem))
  assert.deepEqual(server.asked('write'), [])
  await save()
  assert.deepEqual(server.asked('write'), [['m', { values: {}, save_id: [{ model: 'line', id: 'id 1' }] }]])
})

// A form in which one save was answered well and the record could not be read again after it.
async function savedUnread(server, recordId, type) {
  const opened = await openForm(server, recordId, true)
  server.reads.push(unanswered)
  type(opened.form)
  assert.equal(await opened.state.save(), undefined, 'the form does not show yet what was kept')
  assert.equal(opened.state.dirty, true)
  return opened
}
const savesSent = (server) => server.asked('create').length + server.asked('write').length

test('a record that could not be read after its save was answered: Save with the same values goes on to reading it', async () => {
  const typed = [[null, (open) => open.setValue('name', 'New')], [1, (open) => typeLines(open, ['one'])]]
  await inTurn(typed, async ([recordId, type]) => {
    const server = serverOf([])
    const { app, state, form: open } = await savedUnread(server, recordId, type)
    try {
      assert.equal(savesSent(server), 1)
      assert.equal(await state.save(), true)
      assert.equal(savesSent(server), 1, 'nothing is made twice')
      assert.deepEqual([state.dirty, state.earlier, open.values.name, open.lines], [false, null, 'Old', {}], 'read again')
      open.setValue('name', 'Newer')
      assert.equal(await state.save(), true, 'a save of its own')
      assert.deepEqual(server.asked('write').at(-1)[1], { ids: [recordId || 5], values: { name: 'Newer' }, was: { name: 'Old' } })
    } finally {
      app.unmount()
    }
  })
})

test('a record that could not be read after its save was answered: with other values the person is told, and nothing is sent', async () => {
  const typed = [
    [null, (open, name) => open.setValue('name', name)],
    [1, (open, name) => typeLines(open, [name])],
  ]
  await inTurn(typed, async ([recordId, type]) => {
    const server = serverOf([])
    const { app, state, form: open } = await savedUnread(server, recordId, (one) => type(one, 'one'))
    try {
      type(open, 'two')
      assert.equal(await state.save(), undefined)
      assert.ok(state.earlier)
      assert.deepEqual(state.placeOfEarlier(), { name: 'action', params: { action: 'm', trail: [String(recordId || 5)] }, query: {} })
      assert.equal(recordId ? namesOfLines(open)[0] : open.values.name, 'two', 'what was typed stays')
      assert.equal(savesSent(server), 1)
    } finally {
      app.unmount()
    }
  })
})

test('a new record saved by leaving, and the form come back to before the other screen was there: the way leads to that record', async () => {
  const server = serverOf([])
  const { app, state, form: open } = await openForm(server)
  try {
    open.setValue('name', 'New')
    assert.equal(await globalThis.__form.leave(), true)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), undefined)
    assert.deepEqual(state.placeOfEarlier(), { name: 'action', params: { action: '1', trail: ['5'] }, query: {} })
    assert.equal(savesSent(server), 1)
  } finally {
    app.unmount()
  }
})

test('once it was read again the form is as it was read, also where its first field was sent and nothing was typed', async () => {
  const server = serverOf([])
  const { app, state, form: open } = await openForm(server, null, true)
  try {
    open.values.name = 'New' // as a model's own reaction sets it while the form opens
    assert.equal(await state.save(), true)
    assert.deepEqual([server.asked('create')[0][1].values, open.touched, state.dirty], [{ name: 'New' }, 0, false])
  } finally {
    app.unmount()
  }
})

test('a changed field whose record could not be read after its save may be changed further: it is sent saying that it came before', async () => {
  const server = serverOf([])
  const { app, state, form: open } = await savedUnread(server, 1, (one) => one.setValue('name', 'New'))
  try {
    open.setValue('name', 'Old')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('write').at(-1)[1], { ids: [1], values: { name: 'Old' }, was: { name: 'Old' }, again: true })
  } finally {
    app.unmount()
  }
})

test('a cell of a line put back to what it was, after a save no answer came to, is sent as a change', async () => {
  const server = serverOf([...SIX])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    open.lineFields.line_ids = { name: fields.name }
    open.lines.line_ids = [{ key: 'a', id: 7, values: { name: 'b' }, original: { name: 'a' }, removed: false }]
    await state.save()
    open.lines.line_ids[0].values.name = 'a'
    assert.equal(state.dirty, true)
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('write').at(-1)[1].values, { line_ids: [[1, 7, { name: 'a' }]] })
    assert.equal(server.asked('write').at(-1)[1].again, true)
  } finally {
    app.unmount()
  }
})

test('a new line taken out after a save no answer came to: the form is not as it was read, and Save asks whether it was kept', async () => {
  const server = serverOf([...SIX, keptLines])
  const { app, state, form: open } = await openForm(server, 1)
  try {
    typeLines(open, ['one'])
    await state.save()
    typeLines(open, [])
    assert.equal(state.dirty, true)
    assert.equal(await state.save(), undefined)
    assert.ok(state.earlier)
    const [, body] = server.asked('write').at(-1)
    assert.deepEqual([body.values, body.save_id], [{}, [{ model: 'line', id: 'id 1' }]])
  } finally {
    app.unmount()
  }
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
