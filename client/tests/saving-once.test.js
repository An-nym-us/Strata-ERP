// Unit tests of a request no answer came to: which answers say nothing of what became of it (api.js), and what the form does then
// (saving-once.js, FormView.vue). The server here keeps one record with a stamp as Strata does, so that what is counted is what was done.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { answerUnsaved, unsavedQuestion } from '../src/forms/leaving.js'
import { inTurn } from '../src/shared/in-turn.js'
import { mountForm } from './form-screen.js'
import { doTimes, rememberValues, waitUntil } from './waiting.js'

const { api: fresh } = await import('../src/server/api.js?unstubbed')
const { parseXml } = await import('../src/views/xml.js')

const putBack = rememberValues(globalThis, 'fetch', 'setTimeout')
afterEach(putBack)

// What a request ends with when `fetch` does this.
async function endOf(fetching, signal, action = 'create', quiet = false) {
  globalThis.fetch = fetching
  return fresh.model('m', action, {}, quiet, signal).then((got) => ({ got }), (problem) => problem)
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

test('a request that was taken back is not one without an answer, and one that waited too long is', async () => {
  const taken = new AbortController()
  taken.abort()
  const problem = await endOf(failing, taken.signal)
  assert.deepEqual([problem.code, problem.unanswered], ['overtaken', false])
  assert.equal((await endOf(answering(200, cut), taken.signal)).unanswered, false)
  assert.equal((await endOf(failing, new AbortController().signal)).unanswered, true)
  const waited = await endOf(failing, AbortSignal.abort(new DOMException('too long', 'TimeoutError')))
  assert.deepEqual([waited.code === 'overtaken', waited.unanswered], [false, true])
})

test('only a change the person asked for may have been done without their knowing: no question, nothing asked quietly, nothing that was answered', async () => {
  const may = async (action, fetching = failing, quiet = false) => (await endOf(fetching, undefined, action, quiet)).mayBeDone
  const changes = ['call/confirm', 'copy', 'create', 'import', 'resequence', 'run_action', 'unlink', 'write']
  assert.deepEqual(await Promise.all(changes.map((action) => may(action))), changes.map(() => true))
  const questions = ['read', 'search', 'onchange', 'copying', 'recreate', 'check_save']
  assert.deepEqual(await Promise.all(questions.map((action) => may(action))), questions.map(() => false))
  assert.equal(await may('import', failing, true), false)
  assert.equal(await may('import', answering(503, LOST)), false, 'nothing was done')
  assert.equal(await may('import', answering(500, LOST)), true)
  assert.equal(await may('import', answering(422, LOST)), false)
})

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  city: { name: 'city', label: 'City', type: 'char' },
  line_ids: { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line' },
}
const form = parseXml('<form><field name="name"/><field name="city"/><field name="line_ids"/></form>')
const ME = { id: 1, name: 'Me' }
const SOMEBODY = { id: 2, name: 'Somebody' }

const problemOf = (status, more) => Object.assign(new Error(more.kind || 'refused'), { status, unanswered: false, ...more })
const unanswered = () => problemOf(0, { kind: 'no answer', unanswered: true })
// How a request may end, given what does it: it never came, only its answer went missing, or the server could not take it now.
const lost = () => {
  throw unanswered()
}
const answerLost = (done) => {
  done()
  throw unanswered()
}
const busy = () => {
  throw problemOf(503, { kind: 'busy', unanswered: true })
}
const SIX = (end) => Array(6).fill(end) // one request and all its further tries

// A server with record 1, or with none yet. Each change, and each look whether a new record is there, ends as the next of `ends` says,
// and every later one well; so each reading with the next of `reads`, and each reaction with the next of `reacts`.
function serverOf(ends = [], { hasStamps = true } = {}) {
  const server = {
    calls: [],
    reads: [],
    reacts: [],
    record: { id: 1, name: 'Old', city: 'Here', write_uid: SOMEBODY }, // null: it is gone
    lines: 0,
    stamp: 10,
    made: new Map(), // by the id of its save
    pressed: 0,
    change(who, values) {
      const { line_ids: commands = [], ...plain } = values
      Object.assign(server.record, plain, { write_uid: who })
      server.lines += commands.length
      server.stamp += 1
    },
    asked: (what) => server.calls.filter(([action]) => action === what).map(([, body]) => body),
  }
  let given = 0
  function requireAsRead({ stamps }) {
    if (stamps && (!server.record || stamps[0] !== server.stamp)) {
      const { id, write_uid: writer } = server.record || {}
      throw problemOf(409, { kind: 'OutOfDate', details: { records: server.record ? [{ id, write_uid: writer, stamp: server.stamp }] : [] } })
    }
  }
  const does = {
    create({ values, save_id: saveId }) {
      const id = server.made.get(saveId)
      if (id || !values) {
        return { id: (id && server.record && id) || null, kept_before: Boolean(id) }
      }
      server.record = { id: 5, name: null, city: null }
      server.change(ME, values)
      server.made.set(saveId, 5)
      return { id: 5 }
    },
    write({ values, was }) {
      const other = Object.keys(was).find((name) => was[name] !== server.record[name] && values[name] !== server.record[name])
      if (other) {
        throw problemOf(409, { kind: 'ChangedMeanwhile', details: { by: SOMEBODY, theirs: { [other]: server.record[other] } } })
      }
      server.change(ME, values)
      return { ok: true }
    },
    unlink() {
      server.record = null
      return { ok: true }
    },
    press() {
      server.pressed += 1
      server.stamp += 1
      return { result: null }
    },
  }
  const endWith = (list, done) => (list.shift() || ((one) => one()))(done)
  server.model = async (_of, action, body) => {
    server.calls.push([action, structuredClone(body)])
    if (action === 'new_id') {
      given += 1
      return { id: `id ${given}` }
    }
    if (action === 'read') {
      return endWith(server.reads, () => ({ records: server.record ? [structuredClone(server.record)] : [], ...(hasStamps ? { stamps: [server.stamp] } : {}) }))
    }
    if (action === 'onchange') {
      return endWith(server.reacts, () => ({ values: body.field ? { city: 'Set by the model' } : {}, value: {}, warning: null }))
    }
    const work = does[action] || (action.startsWith('call/') && does.press)
    return work ? endWith(ends, () => {
      requireAsRead(body)
      return work(body)
    }) : { values: {}, value: {}, warning: null }
  }
  return server
}

// Runs `work` with the form of record 1, or of a new one, which is taken away after it; `waits`: how long it waited before each
// further try, none of which takes time here.
async function withForm(server, work, { isNew = false, inWindow = false } = {}) {
  const may = { create: true, write: true, unlink: true }
  const recordId = isNew ? null : 1
  const props = { model: 'm', screens: { fields, form, may, actions: [], documents: [], printers: [] }, recordId, action: null, trail: { action: 1, record: recordId || 'new', links: [], from: null }, crumbs: [], inWindow }
  const opened = await mountForm(props, server)
  const waits = []
  globalThis.setTimeout = (then, wait) => {
    waits.push(wait)
    return setImmediate(then)
  }
  try {
    await work({ ...opened, waits, notices: globalThis.__form.notices })
    assert.deepEqual(opened.drawingWentWrong(), [])
  } finally {
    opened.app.unmount()
  }
}
// The person has typed new lines with these names.
function typeLines(open, names) {
  open.lineFields.line_ids = { name: fields.name }
  open.lines.line_ids = names.map((name) => ({ key: name, id: 0, values: { name }, original: {}, removed: false }))
}
const button = (name) => ({ tag: 'button', attrs: { name, type: 'object' } })
const stampsOf = (server, action) => server.asked(action).map(({ stamps }) => stamps && stamps[0])

test('each save says which version the form has read, and the next one the version that came of it', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open, waits }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), true)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('write'), [
      { ids: [1], values: { name: 'New' }, was: { name: 'Old' }, stamps: [10] },
      { ids: [1], values: { name: 'Newer' }, was: { name: 'New' }, stamps: [11] },
    ])
    assert.deepEqual(waits, [])
  })
})

test('a first try for a version that is not the last goes once more for that one: another field of somebody else\'s bothers nobody, the same one is asked about', async () => {
  await inTurn([['city', 'There'], ['name', 'Theirs']], async ([name, value]) => {
    const server = serverOf()
    await withForm(server, async ({ state, form: open, notices }) => {
      open.setValue('name', 'Mine')
      server.change(SOMEBODY, { [name]: value })
      const isSame = name === 'name'
      assert.equal(await state.save(), isSame ? undefined : true)
      assert.deepEqual(stampsOf(server, 'write'), [10, 11])
      assert.deepEqual([server.record.name, server.record.city], isSame ? ['Theirs', 'Here'] : ['Mine', 'There'])
      assert.deepEqual([state.clash?.theirs, state.unsure, notices], [isSame ? { name: 'Theirs' } : undefined, null, []])
    })
  })
})

test('where others save all the while it is sent six times at the most, and the person is told that nothing was done', async () => {
  const overtaken = (server) => (done) => {
    server.change(SOMEBODY, { city: `${server.stamp}` })
    return done()
  }
  const ends = []
  const server = serverOf(ends)
  ends.push(...Array(9).fill(overtaken(server)))
  await withForm(server, async ({ state, form: open, notices }) => {
    open.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    assert.equal(server.asked('write').length, 6)
    assert.deepEqual([state.unsure, open.values.name, notices], [null, 'Mine', ['OutOfDate']])
  })
})

test('a save whose answer alone went missing is sent again for the same version, found out of date, and the record read: it was kept, once', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, form: open, waits, notices }) => {
    open.setValue('name', 'New')
    typeLines(open, ['one'])
    assert.equal(await state.save(), true)
    assert.deepEqual([waits, stampsOf(server, 'write')], [[1000], [10, 10]])
    assert.deepEqual([server.lines, server.record.name, open.values.name], [1, 'New', 'New'])
    assert.deepEqual([state.dirty, state.unsure, open.lines, notices], [false, null, {}, []])
    assert.equal(globalThis.__form.saved, 1)
  })
})

test('a save that never came is done by the next try', async () => {
  const server = serverOf([lost, lost])
  await withForm(server, async ({ state, form: open, waits }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), true)
    assert.deepEqual([waits, server.lines, state.unsure], [[1000, 2000], 1, null])
  })
})

test('where somebody else saved after a try without an answer nobody knows: the record as it is, what was typed beside it, and nothing sent again', async () => {
  await inTurn([lost, answerLost], async (end) => {
    const ends = []
    const server = serverOf(ends)
    ends.push((done) => {
      try {
        return end(done)
      } finally {
        server.change(SOMEBODY, { name: 'Theirs' })
      }
    })
    await withForm(server, async ({ state, form: open, notices }) => {
      open.setValue('name', 'Mine')
      typeLines(open, ['one', 'two'])
      assert.equal(await state.save(), undefined)
      assert.deepEqual([open.values.name, state.dirty, server.asked('write').length], ['Theirs', false, 2])
      assert.match(state.unsure.text, /not known whether your save was kept/u)
      assert.deepEqual(state.unsure.typed, [{ label: 'Name', name: 'name', value: 'Mine' }, { label: 'Lines', text: 'one; two' }])
      assert.deepEqual([notices, globalThis.__form.saved], [[], 0])
      const sent = server.asked('write').length
      const leaving = globalThis.__form.leave()
      await waitUntil(() => unsavedQuestion.answer, 'the question before leaving')
      answerUnsaved('stay')
      assert.equal(await leaving, false)
      assert.equal(server.asked('write').length, sent)
    })
  })
})

test('the person\'s own save from elsewhere is not taken for this one: what was typed is not in the record', async () => {
  const ends = []
  const server = serverOf(ends)
  ends.push(() => {
    server.change(ME, { city: 'Of another tab' })
    throw unanswered()
  })
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([open.values.name, state.unsure.typed[0].value], ['Old', 'Mine'])
  })
})

test('after the last try without an answer the notice stays, also where all was put back, until Save finds out', async () => {
  await inTurn([lost, answerLost], async (end) => {
    const server = serverOf(SIX(end))
    await withForm(server, async ({ state, form: open, waits, notices }) => {
      open.setValue('name', 'New')
      assert.equal(await state.save(), undefined)
      assert.equal(waits.length, end === lost ? 5 : 1)
      if (end === lost) {
        assert.deepEqual([waits, notices, open.busy], [[1000, 2000, 4000, 8000, 15_000], [], false])
        assert.deepEqual(state.unsure, { text: 'It is not known whether this was saved. Press Save to find out.', isSave: true })
        open.setValue('name', 'Old')
        assert.equal(state.dirty, true)
        open.setValue('name', 'New')
      }
      assert.equal(await state.save(), end === lost ? true : undefined)
    })
  })
})

test('Discard and leaving ask first while it is not known whether a save was kept, of a new record too', async () => {
  await inTurn([false, true], async (isNew) => {
    const server = serverOf(SIX(lost))
    await withForm(server, async ({ state, form: open, pushed }) => {
      open.setValue('name', 'New')
      await state.save()
      const leaving = globalThis.__form.leave()
      await waitUntil(() => unsavedQuestion.answer, 'the question before leaving')
      answerUnsaved('stay')
      assert.equal(await leaving, false)
      globalThis.__form.isSure = false
      await state.discard()
      assert.equal(globalThis.__form.asked.length, 1)
      assert.deepEqual([open.values.name, state.unsure.isSave, pushed], ['New', true, []])
      globalThis.__form.isSure = true
      await state.discard()
      assert.equal(state.unsure, null)
      assert.equal(await globalThis.__form.leave(), true)
    }, { isNew })
  })
})

test('a record that went meanwhile: what was typed is shown, whether it was kept is said as far as it is known, and it can be left', async () => {
  await inTurn([[[], /nothing of this was kept/u], [[lost], /not known whether your save was kept/u]], async ([ends, words]) => {
    const server = serverOf(ends)
    await withForm(server, async ({ state, form: open }) => {
      open.setValue('name', 'Mine')
      server.record = null
      assert.equal(await state.save(), undefined)
      assert.equal(state.missing, true)
      assert.match(state.unsure.text, words)
      assert.deepEqual(state.unsure.typed, [{ label: 'Name', name: 'name', value: 'Mine' }])
      assert.equal(await globalThis.__form.leave(), true)
    })
  })
})

test('a server that gives no stamps is sent a change once', async () => {
  const server = serverOf([lost], { hasStamps: false })
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([server.asked('write').length, state.unsure.isSave], [1, true])
  })
})

test('a new record brings the id it is to have; after a try without an answer the server is asked whether it is there', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    typeLines(open, ['one'])
    assert.equal(await state.save(), true)
    const values = { name: 'New', line_ids: [[0, 0, { name: 'one' }]] }
    assert.deepEqual(server.asked('create'), [{ values, context: {}, save_id: 'id 1' }, { save_id: 'id 1' }])
    assert.deepEqual([server.lines, pushed.length], [1, 1])
  }, { isNew: true })
})

test('a new record that is not there after a try without an answer is made only when Save is pressed once more', async () => {
  const server = serverOf([lost])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    assert.equal(state.unsure.text, 'This was not saved yet. Press Save again to save it.')
    assert.deepEqual([server.made.size, server.asked('create').length, pushed], [0, 2, []])
    assert.equal(await state.save(), true)
    assert.deepEqual([server.made.size, server.asked('create').at(-1)], [1, { values: { name: 'New' }, context: {}, save_id: 'id 1' }])
  }, { isNew: true })
})

test('what was typed after a new record was kept stays in the form, which leads to that record', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.earlier, open.values.name, server.record.name, pushed], [5, 'Newer', 'New', []])
    assert.deepEqual(state.placeOfEarlier(), { name: 'action', params: { action: '1', trail: ['5'] }, query: {} })
  }, { isNew: true })
})

test('a server that says it cannot take it now (503) has done nothing: the same is sent again, a new record with all its values', async () => {
  await inTurn([true, false], async (isNew) => {
    const server = serverOf([busy, busy])
    await withForm(server, async ({ state, form: open }) => {
      open.setValue('name', 'New')
      assert.equal(await state.save(), true)
      const sent = server.asked(isNew ? 'create' : 'write')
      assert.deepEqual(sent, [sent[0], sent[0], sent[0]])
      assert.deepEqual(sent[0].values, { name: 'New' })
    }, { isNew })
  })
})

test('a refusal is not sent again, and the save after it is one of its own', async () => {
  const refuse = () => {
    throw problemOf(422, {})
  }
  await inTurn([true, false], async (isNew) => {
    const server = serverOf([refuse])
    await withForm(server, async ({ state, form: open, waits, notices }) => {
      open.setValue('name', 'New')
      assert.equal(await state.save(), false)
      assert.deepEqual([waits, notices, state.unsure], [[], ['refused'], null])
      assert.equal(await state.save(), true)
    }, { isNew })
  })
})

test('a button is pressed for the version that was read, never again by itself, and the same press after no answer does nothing twice', async () => {
  await inTurn([lost, answerLost], async (end) => {
    const server = serverOf([end])
    await withForm(server, async ({ state, form: open, waits }) => {
      await open.press(button('confirm'))
      assert.deepEqual([waits, server.asked('call/confirm')], [[], [{ ids: [1], stamps: [10] }]])
      assert.match(state.unsure.text, /^It is not known whether this was done/u)
      await open.press(button('confirm'))
      assert.equal(server.pressed, 1)
      assert.deepEqual(stampsOf(server, 'call/confirm'), [10, 10])
      if (end === answerLost) { // it was done the first time: the record is shown as it is now
        assert.match(state.unsure.text, /^This record was changed since you pressed/u)
        await open.press(button('confirm'))
        assert.equal(server.pressed, 2, 'having looked, they may press it again')
      }
      assert.equal(state.unsure, null)
    })
  })
})

test('a record whose deletion got no answer is gone: pressed again it is no error, and the form is left', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, pushed, notices }) => {
    await state.remove()
    assert.deepEqual([pushed, state.missing], [[], false])
    await state.remove()
    assert.deepEqual([pushed.length, notices, state.unsure], [1, [], null])
  })
})

test('where the record cannot be read after its save the button waits, nobody is told that all went well, and Save reads it', async () => {
  await inTurn([true, false], async (isNew) => {
    const server = serverOf()
    await withForm(server, async ({ state, form: open, notices }) => {
      server.reads.push(lost)
      open.setValue('name', 'New')
      await open.press(button('confirm'))
      assert.deepEqual([server.pressed, globalThis.__form.saved, notices], [0, 0, ['no answer']])
      assert.match(state.unsure.text, /^This was saved, but the record could not be read again/u)
      assert.equal(await state.save(), true)
      assert.deepEqual([server.pressed, server.stamp, state.unsure, state.dirty, open.values.name], [0, 11, null, false, 'New'])
    }, { isNew, inWindow: true })
  })
})

test('what the model says of a typed value is asked again, and without it the save stops and says so', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open, waits, notices }) => {
    server.reacts.push(...SIX(lost), ...SIX(lost))
    open.setValue('name', 'New')
    await open.commit('name')
    assert.equal(waits.length, 5)
    assert.equal(await state.save(), false)
    assert.deepEqual([server.asked('write'), notices.length, state.dirty], [[], 1, true])
    assert.match(notices[0], /^Nothing was saved/u)
    assert.equal(await state.save(), true)
    assert.equal(server.record.city, 'Set by the model')
  })
})

test('what is typed while a button of a line works stays', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open }) => {
    const answer = server.model
    globalThis.__form.model = async (...asked) => {
      open.setValue('name', 'Typed meanwhile')
      return answer(...asked)
    }
    await open.pressLines(button('split'), 'line', [7])
    assert.deepEqual([server.pressed, open.values.name, state.newer], [1, 'Typed meanwhile', { who: '' }])
  })
})

test('a save and what the model says of a value are waited for longer than the server works on one, and no longer', async () => {
  const LONGEST = 150_000
  const timeout = AbortSignal.timeout
  const times = []
  AbortSignal.timeout = (time) => {
    times.push(time)
    return timeout.call(AbortSignal, time)
  }
  const server = serverOf()
  try {
    await withForm(server, async ({ state, form: open }) => {
      const signals = []
      globalThis.__form.model = (...asked) => {
        signals.push([asked[1], asked[4] instanceof AbortSignal])
        return server.model(...asked)
      }
      open.setValue('name', 'New')
      await open.commit('name')
      await state.save()
      assert.deepEqual(signals.slice(0, 2), [['onchange', true], ['write', true]])
      assert.deepEqual(new Set(times), new Set([LONGEST]))
    })
  } finally {
    AbortSignal.timeout = timeout
  }
})

// Begins a save no answer comes to, and holds its next try back until `goOn` is called.
async function heldBack({ state, form: open }) {
  let goOn = null
  globalThis.setTimeout = (then) => {
    goOn = then
  }
  open.setValue('name', 'New')
  const saving = state.save()
  await waitUntil(() => goOn, 'the save to wait for its next try')
  return { saving, goOn }
}

test('a second press while a save is to be sent again waits for that one, and a form that is gone sends nothing again', async () => {
  const server = serverOf([lost])
  await withForm(server, async (opened) => {
    const { saving, goOn } = await heldBack(opened)
    const second = opened.state.save()
    goOn()
    assert.deepEqual(await Promise.all([saving, second]), [true, true])
    assert.equal(server.asked('write').length, 2)
  })
  const another = serverOf([lost])
  await withForm(another, async (opened) => {
    const { saving, goOn } = await heldBack(opened)
    opened.app.unmount()
    goOn()
    assert.ok(!(await saving))
    assert.equal(another.asked('write').length, 1)
  }).catch((problem) => assert.match(String(problem), /unmount/u))
})

test('a save that was done has its first try come late: it is of another version by then, and does nothing', async () => {
  const server = serverOf([lost])
  await withForm(server, async ({ state, form: open }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), true)
    await assert.rejects(server.model('m', 'write', server.asked('write')[0]), { kind: 'OutOfDate' })
    assert.equal(server.lines, 1)
    await doTimes(2, () => assert.rejects(server.model('m', 'write', server.asked('write')[1]), { kind: 'OutOfDate' }))
  })
})
