// Unit tests of a request no answer came to: which answers say nothing of what became of it (api.js), and what the form does then
// (saving-once.js, FormView.vue). The server here keeps one record with a stamp as Strata does, so that what is counted is what was done.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { answerUnsaved, unsavedQuestion } from '../src/forms/leaving.js'
import { inTurn } from '../src/shared/in-turn.js'
import { mountForm } from './form-screen.js'
import { doTimes, rememberValues, waitUntil } from './waiting.js'

const { api: fresh } = await import('../src/server/api.js?unstubbed')
const { attempt, state: shared } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')

const putBack = [rememberValues(globalThis, 'fetch', 'setTimeout'), rememberValues(AbortSignal, 'timeout'), rememberValues(Date, 'now')]
afterEach(() => putBack.forEach((put) => put()))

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

test('of several calls that are kept together the same is known: done perhaps where one of them is a change', async () => {
  const may = (...actions) => fresh.together(actions.map((action) => ['m', action, {}])).catch((problem) => problem.mayBeDone)
  globalThis.fetch = failing
  assert.deepEqual([await may('search', 'write', 'search'), await may('search', 'read')], [true, false])
})

test('that it is not known whether something was done is told until it is clicked away, any other refusal for a while', async () => {
  const waits = []
  globalThis.setTimeout = (_then, wait) => waits.push(wait)
  const refuse = (more) => attempt(() => Promise.reject(Object.assign(new Error('refused'), more)))
  await refuse({ mayBeDone: true })
  assert.match(shared.message.text, /^No answer came, so it is not known/u)
  assert.deepEqual(waits, [])
  await refuse({ mayBeDone: false })
  assert.deepEqual([shared.message.text, waits], ['refused', [9000]])
})

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  city: { name: 'city', label: 'City', type: 'char' },
  tag_ids: { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 'tag' },
  line_ids: { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line' },
}
const form = parseXml('<form><field name="name"/><field name="city"/><field name="tag_ids" invisible="1"/><field name="line_ids" invisible="1"/></form>')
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
    record: { id: 1, name: 'Old', city: 'Here', tag_ids: [5, 9], write_uid: SOMEBODY, write_date: 'at 10' }, // null: it is gone
    lines: 0,
    stamp: 10,
    made: new Map(), // by the id of its save
    pressed: 0,
    change(who, values) {
      const { line_ids: commands = [], ...plain } = values
      server.stamp += 1
      Object.assign(server.record, plain, { write_uid: who, write_date: `at ${server.stamp}` })
      server.record.tag_ids?.sort((one, other) => one - other) // as links are kept
      server.lines += commands.length
    },
    asked: (what) => server.calls.filter(([action]) => action === what).map(([, body]) => body),
  }
  let given = 0
  function requireAsRead({ stamps }) {
    if (stamps && (!server.record || stamps[0] !== server.stamp)) {
      const { id, write_uid: writer, write_date: written } = server.record || {}
      throw problemOf(409, { kind: 'OutOfDate', details: { records: server.record ? [{ id, write_uid: writer, write_date: written, stamp: server.stamp }] : [] } })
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
      return endWith(server.reacts, () => ({ value: body.field === 'name' ? { city: 'Set by the model' } : {}, warning: null }))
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
// What the person says from now on where they are asked whether to go on.
const answerSure = (isSure) => Object.assign(globalThis.__form, { isSure })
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

test('lines and links are not put over what somebody else did since: nothing is saved, and the next Save does it, as the person was told', async () => {
  await inTurn([(open) => typeLines(open, ['one']), (open) => open.setValue('tag_ids', [5])], async (change) => {
    const server = serverOf()
    await withForm(server, async ({ state, form: open, notices }) => {
      change(open)
      server.change(SOMEBODY, { city: 'There' })
      const before = structuredClone(server.record)
      assert.equal(await state.save(), undefined)
      assert.deepEqual([stampsOf(server, 'write'), server.record, server.lines], [[10], before, 0])
      assert.deepEqual([state.newer, state.dirty, state.unsure.isSave, notices], [{ who: 'Somebody' }, true, true, []])
      assert.match(state.unsure.text, /^Not saved/u)
      assert.equal(await state.save(), true)
      assert.deepEqual([stampsOf(server, 'write'), state.unsure, state.newer], [[10, 11], null, null])
    })
  })
})

test('a button and a deletion of a record that is another by now are not done: it is read again, and the person is told to look', async () => {
  await inTurn([['call/confirm', ({ form: open }) => open.press(button('confirm'))], ['unlink', ({ state }) => state.remove()]], async ([action, press]) => {
    const server = serverOf()
    await withForm(server, async (screen) => {
      server.change(SOMEBODY, { name: 'Theirs' })
      await press(screen)
      assert.deepEqual([stampsOf(server, action), server.pressed, screen.pushed, screen.form.values.name], [[10], 0, [], 'Theirs'])
      assert.match(screen.state.unsure.text, /^This record was changed meanwhile/u)
    })
  })
})

test('a record that is out of reach when it is to be deleted is not said to be deleted', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, pushed }) => {
    server.record = null
    await state.remove()
    assert.deepEqual([state.missing, pushed], [true, []])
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
    assert.equal(await state.save(), false)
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

// Has the next try end as `end` says, and somebody save right after it.
function andThen(ends, end, save) {
  ends.push((done) => {
    try {
      return end(done)
    } finally {
      save()
    }
  })
}

test('where somebody else saved the same field after a try without an answer, theirs and mine are shown, and nothing is sent by itself', async () => {
  await inTurn([lost, answerLost], async (end) => {
    const ends = []
    const server = serverOf(ends)
    andThen(ends, end, () => server.change(SOMEBODY, { name: 'Theirs', city: 'There' }))
    await withForm(server, async ({ state, form: open, notices }) => {
      open.setValue('name', 'Mine')
      assert.equal(await state.save(), undefined)
      assert.deepEqual([open.values.name, open.values.city, state.clash.theirs], ['Mine', 'There', { name: 'Theirs' }])
      assert.match(state.clash.message, /^Somebody saved this record since\. It is not known whether your save was kept/u)
      assert.deepEqual([server.asked('write').length, notices, globalThis.__form.saved, state.dirty], [2, [], 0, true])
      assert.equal(await state.save(), undefined, 'not chosen yet')
      assert.equal(server.record.name, 'Theirs')
      state.keepMine('name')
      assert.equal(await state.save(), true)
      assert.equal(server.record.name, 'Mine')
    })
  })
})

test('where the record holds what was typed it is shown, whoever wrote last', async () => {
  const ends = []
  const server = serverOf(ends)
  andThen(ends, answerLost, () => server.change(SOMEBODY, { city: 'There' }))
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'Mine')
    assert.equal(await state.save(), true)
    assert.deepEqual([open.values.name, open.values.city, state.clash, state.unsure, state.dirty], ['Mine', 'There', null, null, false])
  })
})

test('lines that may be in the record already stay as typed beside the offer of the new version, and are not sent again', async () => {
  await inTurn([lost, answerLost], async (end) => {
    const ends = []
    const server = serverOf(ends)
    andThen(ends, end, () => server.change(SOMEBODY, { city: 'There' }))
    await withForm(server, async ({ state, form: open }) => {
      typeLines(open, ['one'])
      const look = async () => {
        assert.equal(await state.save(), undefined)
        assert.deepEqual([state.newer, open.lines.line_ids.length, state.unsure.isSave], [{ who: 'Somebody', id: 1 }, 1, true])
        assert.equal(server.lines, end === lost ? 0 : 1)
      }
      await look()
      await look() // pressing Save again changes nothing
      await state.showNewer()
      assert.equal(globalThis.__form.asked.length, 1, 'what was typed goes with it')
      assert.deepEqual([state.newer, state.unsure, state.dirty, open.values.city], [null, null, false, 'There'])
      typeLines(open, ['one'])
      assert.equal(await state.save(), true, 'of the new version')
      assert.equal(server.lines, end === lost ? 1 : 2)
    })
  })
})

test('lines are not taken for kept because the person wrote last before them: a button of somebody else\'s gives a new version, and writes nothing', async () => {
  const ends = []
  const server = serverOf(ends)
  server.record.write_uid = ME
  andThen(ends, lost, () => (server.stamp += 1))
  await withForm(server, async ({ state, form: open }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.newer, open.lines.line_ids.length, server.lines, globalThis.__form.saved], [{ who: '', id: 1 }, 1, 0, 0])
  })
})

test('what was sent without an answer and put back since is asked about: the record may hold it', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'New')
    open.setValue('city', 'There')
    assert.equal(await state.save(), undefined)
    open.setValue('name', 'Old')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.clash.theirs, open.values.name, open.values.city], [{ name: 'New' }, 'Old', 'There'])
    state.keepMine('name')
    assert.equal(await state.save(), true)
    assert.equal(server.record.name, 'Old')
  })
})

test('links the server gives in another order than they were picked in are the same', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('tag_ids', [5, 9, 3])
    assert.equal(await state.save(), true)
    assert.deepEqual([server.record.tag_ids, state.clash], [[3, 5, 9], null])
  })
})

test('the person\'s own save from elsewhere is not taken for this one: what was typed is not in the record', async () => {
  const ends = []
  const server = serverOf(ends)
  andThen(ends, lost, () => server.change(ME, { city: 'Of another tab' }))
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([open.values.name, open.values.city, state.clash.theirs], ['Mine', 'Of another tab', { name: 'Old' }])
  })
})

test('after the last try without an answer the notice stays, also where all was put back, until Save finds out', async () => {
  await inTurn([0, 1], async (kept) => {
    const ends = SIX(lost)
    const server = serverOf(ends)
    await withForm(server, async ({ state, form: open, waits, notices }) => {
      open.setValue('name', 'New')
      assert.equal(await state.save(), undefined)
      assert.deepEqual([waits, notices, open.busy], [[1000, 2000, 4000, 8000, 15_000], [], false])
      assert.deepEqual(state.unsure, { text: 'It is not known whether this was saved. Press Save to find out.', isSave: true })
      open.setValue('name', 'Old')
      assert.equal(state.dirty, true)
      if (kept) { // the first try comes after all
        await server.model('m', 'write', server.asked('write')[0])
      }
      assert.equal(await state.save(), kept ? undefined : true)
      assert.deepEqual([open.values.name, state.dirty, Boolean(state.unsure)], [kept ? 'New' : 'Old', false, Boolean(kept)], 'the record as it is now')
    })
  })
})

// The same with live screens and without them: what becomes of a save is the stamp's to say, and live only tells of it sooner.
test('a form does the same whether its server tells of changes by itself or has that switched off', async () => {
  const outcome = async (isLive, name, end) => {
    const ends = []
    const server = serverOf(ends)
    let result = null
    await withForm(server, async ({ state, form: open }) => {
      const change = async (who, values) => {
        const before = { records: [structuredClone(server.record)] }
        server.change(who, values)
        if (isLive) {
          globalThis.__form.follows.options.news([{ model: 'm', action: 'read', before, answer: { records: [structuredClone(server.record)] }, mine: who === ME }])
          await waitUntil(() => !open.busy, 'the form to be read')
        }
      }
      await change(SOMEBODY, { city: 'Before' })
      if (isLive) {
        assert.equal(state.newer.who, 'Somebody')
        await state.showNewer()
      }
      open.setValue('name', 'Mine')
      if (end) {
        ends.push(end)
      }
      await change(SOMEBODY, { [name]: 'Theirs' })
      const sent = server.asked('write').length
      const saved = await state.save()
      if (isLive) { // it held the version that live had it read: only the change after that one was news to the server
        assert.equal(stampsOf(server, 'write')[sent], 11)
      }
      result = [saved, server.record.name, server.record.city, open.values.name, state.clash && state.clash.theirs]
    })
    return result
  }
  const cases = ['city', 'name'].flatMap((name) => [null, lost].map((end) => [name, end]))
  const both = await inTurn(cases, async ([name, end]) => [await outcome(true, name, end), await outcome(false, name, end)])
  both.forEach(([live, off]) => assert.deepEqual(live, off))
  assert.deepEqual(both.map(([one]) => one[0]), [true, undefined, undefined, undefined])
})

test('a save right after live had the form read again is of the version that was read, and is done at once', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open }) => {
    server.change(ME, { city: 'Of a button' })
    await globalThis.__form.follows.reload(true)
    open.setValue('name', 'Mine')
    assert.equal(await state.save(), true)
    assert.deepEqual(stampsOf(server, 'write'), [11])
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
      answerSure(false)
      await state.discard()
      assert.equal(globalThis.__form.asked.length, 1)
      assert.deepEqual([open.values.name, state.unsure.isSave, pushed], ['New', true, []])
      answerSure(true)
      await state.discard()
      assert.equal(state.unsure, null)
      assert.equal(await globalThis.__form.leave(), true)
    }, { isNew })
  })
})

test('a record that went meanwhile: what was typed stays until the person leaves, which they can', async () => {
  await inTurn([[], [lost]], async (ends) => {
    const server = serverOf(ends)
    await withForm(server, async ({ state, form: open }) => {
      open.setValue('name', 'Mine')
      server.record = null
      assert.equal(await state.save(), undefined)
      assert.match(state.unsure.text, /^This record is gone/u)
      assert.deepEqual([state.missing, open.values.name], [false, 'Mine'])
      const leaving = globalThis.__form.leave()
      await waitUntil(() => unsavedQuestion.answer, 'the question before leaving')
      answerUnsaved('discard')
      assert.equal(await leaving, true)
      await state.discard()
      assert.equal(state.missing, true)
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

test('a new record brings the id it is to have; after a try without an answer the same is sent again, and it is there once', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    typeLines(open, ['one'])
    assert.equal(await state.save(), true)
    const values = { name: 'New', line_ids: [[0, 0, { name: 'one' }]] }
    const sent = { values, context: {}, save_id: 'id 1' }
    assert.deepEqual(server.asked('create'), [sent, sent])
    assert.deepEqual([server.lines, pushed.length], [1, 1])
  }, { isNew: true })
})

test('a new record whose first try never came is made by the next one, and a first try that comes later finds it there', async () => {
  const server = serverOf([lost])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), true)
    assert.deepEqual([server.made.size, server.asked('create').length, pushed.length], [1, 2, 1])
    assert.deepEqual(await server.model('m', 'create', server.asked('create')[0]), { id: 5, kept_before: true })
  }, { isNew: true })
})

test('a new record that was kept without what was typed after the first try is not taken for saved with it', async () => {
  const ends = [answerLost, ...Array(5).fill(lost)]
  const server = serverOf(ends)
  await withForm(server, async ({ state, form: open }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    open.setValue('city', 'Typed later')
    ends.push(...SIX(lost))
    assert.equal(await state.save(), undefined)
    assert.equal(await state.save(), undefined)
    assert.deepEqual([server.made.size, state.clash?.theirs, open.values.city], [1, { city: null }, 'Typed later'])
  }, { isNew: true })
})

const placeOfRecord = { name: 'action', params: { action: '1', trail: ['5'] }, query: {} }

test('what was typed after a new record was kept is a change of that record: theirs and mine, and Save goes on to it', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open, pushed }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    open.setValue('name', 'Newer')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.clash.theirs, open.values.name, server.record.name, pushed], [{ name: 'New' }, 'Newer', 'New', []])
    state.keepMine('name')
    assert.equal(await state.save(), true)
    assert.deepEqual([server.record.name, server.made.size, pushed], ['Newer', 1, [placeOfRecord]])
  }, { isNew: true })
})

test('lines typed after a new record was kept stay beside the offer of that record, and are not added to it', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open, pushed }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), undefined)
    typeLines(open, ['one', 'two'])
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.newer, open.lines.line_ids.length, server.lines, pushed], [{ who: '', id: 5 }, 2, 1, []])
    await state.showNewer()
    assert.deepEqual([server.lines, pushed], [1, [placeOfRecord]])
  }, { isNew: true })
})

test('a new record that was kept with lines the person has taken out since is offered to them', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), undefined)
    typeLines(open, [])
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.newer, state.unsure.isSave, server.lines], [{ who: '', id: 5 }, true, 1])
  }, { isNew: true })
})

test('in a window, a record that was kept and cannot be read stays a new one in its form: its lines are not added to it', async () => {
  const server = serverOf([answerLost, ...Array(5).fill(lost)])
  await withForm(server, async ({ state, form: open }) => {
    typeLines(open, ['one'])
    assert.equal(await state.save(), undefined)
    typeLines(open, ['one', 'two'])
    assert.equal(await state.save(), undefined)
    server.reads.push(lost)
    await state.showNewer()
    assert.equal(await state.save(), undefined)
    assert.deepEqual([state.newer, server.lines, server.asked('write')], [{ who: '', id: 5 }, 1, []])
    await state.showNewer()
    assert.deepEqual([open.id, state.dirty, state.unsure], [5, false, null])
  }, { isNew: true, inWindow: true })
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
        assert.match(state.unsure.text, /^This record was changed meanwhile/u)
        await open.press(button('confirm'))
        assert.equal(server.pressed, 2, 'having looked, they may press it again')
      }
      assert.equal(state.unsure, null)
    })
  })
})

test('nothing can be typed or pressed while something is asked of the record, and after an answer the form is left without a question', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open }) => {
    const wasBusy = []
    globalThis.__form.model = (...asked) => {
      wasBusy.push([asked[1], open.busy])
      return server.model(...asked)
    }
    await open.press(button('confirm'))
    assert.equal(open.busy, false)
    assert.deepEqual([await globalThis.__form.leave(), globalThis.__form.asked], [true, []])
    await state.remove()
    assert.deepEqual(wasBusy.filter(([action]) => action !== 'read'), [['call/confirm', true], ['unlink', true]])
  })
})

test('a button that got no answer: what is typed after it is not saved over it, leaving asks, and the person is told to look', async () => {
  const server = serverOf([answerLost])
  await withForm(server, async ({ state, form: open }) => {
    await open.press(button('confirm'))
    answerSure(false)
    assert.equal(await globalThis.__form.leave(), false)
    assert.match(globalThis.__form.asked[0], /^Discard it\?/u)
    open.setValue('name', 'Typed')
    await open.press(button('confirm'))
    assert.deepEqual([server.pressed, state.clash.theirs, open.values.name], [1, { name: 'Old' }, 'Typed'])
    assert.match(state.clash.message, /^This record was changed meanwhile/u)
    assert.match(state.unsure.text, /^This record was changed meanwhile/u)
  })
})

test('a button on a new record is pressed for the version that was made, and where no answer comes the person is told on the screen of that record', async () => {
  const ends = [(done) => done(), answerLost]
  const server = serverOf(ends)
  await withForm(server, async ({ form: open, notices, pushed }) => {
    open.setValue('name', 'New')
    await open.press(button('confirm'))
    assert.deepEqual([pushed, stampsOf(server, 'call/confirm'), server.pressed], [[placeOfRecord], [11], 1])
    assert.deepEqual(notices, ['no answer'])
  }, { isNew: true })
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

test('a save waits for what the model says of every value typed, not of the last one alone', async () => {
  const server = serverOf()
  await withForm(server, async ({ state, form: open }) => {
    server.reacts.push(lost)
    open.setValue('name', 'New')
    open.commit('name')
    open.setValue('tag_ids', [5])
    open.commit('city')
    assert.equal(await state.save(), true)
    assert.deepEqual([server.asked('onchange').length, server.record.city], [3, 'Set by the model'])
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
  const { timeout } = AbortSignal
  const times = []
  AbortSignal.timeout = (time) => {
    times.push(time)
    return timeout.call(AbortSignal, time)
  }
  const server = serverOf()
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
})

test('where the connection hangs, each try for as long as an answer is waited for, the person is told after the first one', async () => {
  let time = Date.now()
  Date.now = () => time
  const hanging = () => {
    time += 150_000
    return lost()
  }
  const server = serverOf([hanging])
  await withForm(server, async ({ state, form: open, waits }) => {
    open.setValue('name', 'New')
    assert.equal(await state.save(), undefined)
    assert.deepEqual([waits, server.asked('write').length, state.unsure.isSave], [[], 1, true])
  })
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
