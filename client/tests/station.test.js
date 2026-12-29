// The Print Station's work (src/documents/station.js): a document is taken for one page alone, asked for again before it is
// printed, and what came of it is said; and a PDF printed in a frame is done when the browser says so. The server is played
// by a function, the browser by plain objects and a clock the tests turn.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { inTurn } from '../src/shared/in-turn.js'
import { doTimes, nextTurn } from './waiting.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { findPrinters, newStationName, printNext, printPdf } = await import('../src/documents/station.js')
const { session } = await import('../src/server/api.js')
const { printOn } = await import('../src/documents/printing.js')
const { answer, state } = await import('../src/shared/store.js')

// A server with one waiting document, that writes down what it is asked. `refuse`: a call it refuses; `file`: whether the PDF is there.
function serve({ jobs = [5], refuse = '', file = true } = {}) {
  const asked = []
  globalThis.fetch = async (url, options = {}) => {
    const name = url.split('/').at(-1)
    const body = options.body ? JSON.parse(options.body) : null
    asked.push([name, ...(body?.args || [])].join(' '))
    const said = {
      claim_job: () => ({ result: jobs.splice(0, 1) }),
      read: () => ({ records: [{ id: body.ids[0], name: 'Order 7', document_id: { id: 9 } }] }),
      renew_claim: () => ({ result: true }),
      end_claim: () => ({ result: true }),
      content: () => null,
    }[name]()
    const ok = name !== refuse && (name !== 'content' || file)
    return { ok, status: ok ? 200 : 422, json: async () => (ok ? said : { error: { message: 'Another station has this document now.' } }), arrayBuffer: async () => 'the PDF' }
  }
  return asked
}

// The same server, that answers one call of end_claim after the other so: a status, with the code it gives, or 0 for no network.
// Gives how often it was told that the document was printed.
function answerEnds(answers) {
  const asked = serve()
  const heard = globalThis.fetch
  globalThis.fetch = async (url, options) => {
    const said = await heard(url, options)
    if (!url.endsWith('end_claim')) {
      return said
    }
    const [status, code = ''] = [answers.shift()].flat()
    if (!status) {
      throw new TypeError('no network')
    }
    return { ...said, ok: status === 200, status, json: async () => ({ result: true, error: { code, message: 'Another station has this document now.' } }) }
  }
  return () => asked.filter((one) => one === 'end_claim front true').length
}

// Whether the promise has its answer by now, and which.
const nowOf = (promise) => Promise.race([promise, nextTurn().then(() => 'waits')])

test('station: every page that prints has a name of its own', () => {
  const names = new Set(Array.from({ length: 50 }, newStationName))
  assert.equal(names.size, 50)
  assert.ok([...names].every((name) => name.length > 10 && name.length <= 64))
})

test('station: a document is taken, asked for again before it is printed, and said to be printed', async () => {
  const asked = serve()
  const printing = async (bytes) => asked.push(`printing ${bytes}`)
  assert.deepEqual(await printNext('front', [1, 2], { print: printing }), { id: 5, name: 'Order 7', document_id: { id: 9 } })
  assert.deepEqual(asked, ['claim_job front', 'read', 'content', 'renew_claim front', 'printing the PDF', 'end_claim front true'])
  assert.equal(await printNext('front', [1, 2], { print: printing }), null) // nothing waits
  assert.equal(asked.at(-1), 'claim_job front')
})

test('station: a document that did not print is given back, and one another station has by now is not printed', async () => {
  const never = async () => assert.fail('it was printed')
  let asked = serve()
  await assert.rejects(printNext('front', [1], { print: async () => false }), (error) => error.unprinted && /did not print Order 7/u.test(error.message))
  assert.equal(asked.at(-1), 'end_claim front false')
  asked = serve({ file: false })
  await assert.rejects(printNext('front', [1], { print: never }), /Order 7 could not be fetched/u)
  assert.equal(asked.at(-1), 'end_claim front false')
  serve({ refuse: 'renew_claim' })
  await assert.rejects(printNext('front', [1], { print: never }), /Another station has this document now/u)
  serve({ refuse: 'end_claim' }) // what cannot be given back does not hide why
  await assert.rejects(printNext('front', [1], { print: async () => false }), /did not print Order 7/u)
  serve({ refuse: 'claim_job' })
  await assert.rejects(printNext('front', [1], { print: never }), (error) => !error.unprinted && error.refused)
})

test('station: refused for its printers it says so, as one may be gone; not so when the server is busy, and of no printer it asks nothing', async () => {
  await inTurn([[403, true], [404, true], [401, false], [409, false], [429, false], [503, false]], async ([status, refused]) => {
    globalThis.fetch = async () => ({ ok: false, status, json: async () => ({ error: { message: 'no' } }) })
    await assert.rejects(printNext('front', [1]), (error) => error.refused === refused)
  })
  const asked = serve()
  assert.equal(await printNext('front', []), null)
  assert.deepEqual(asked, [])
})

test('station: its printers are those that name the account logged in', async () => {
  session.user = { uid: 3 }
  const bodies = []
  globalThis.fetch = async (url, options) => {
    bodies.push([url.split('/').slice(-2).join('/'), JSON.parse(options.body).domain])
    return { ok: true, status: 200, json: async () => ({ records: [{ id: 1, name: 'Desk' }] }) }
  }
  assert.deepEqual(await findPrinters(), [{ id: 1, name: 'Desk' }])
  assert.deepEqual(bodies, [['ir.printer/search', [['station_user_id', '=', 3]]]])
})

test('station: that a document was printed is said until the server hears it, or refuses it for good', async (context) => {
  context.mock.timers.enable({ apis: ['setTimeout'] })
  session.user = { uid: 3 }
  await inTurn([200, 400, 403, 422, 499], async (last) => {
    const told = answerEnds([0, 401, 408, 409, 429, 500, 503, last])
    const why = []
    const unheard = (name, reason) => why.push([name, reason])
    const printing = printNext('front', [1], { print: async () => true, unheard })
    await doTimes(7, async (before) => {
      assert.equal(await nowOf(printing), 'waits')
      assert.equal(told(), before + 1)
      assert.equal(why.length, before + 1) // the page says each time why it prints nothing else
      context.mock.timers.tick(2999)
      assert.equal(await nowOf(printing), 'waits')
      assert.equal(told(), before + 1)
      context.mock.timers.tick(1)
    })
    assert.equal((await printing).name, 'Order 7')
    assert.equal(told(), 8)
    assert.equal(why.length, 7)
    assert.deepEqual(why[1], ['Order 7', 'Another station has this document now.'])
  })
})

test('station: what the server wants of the account first is no answer about the document', async (context) => {
  context.mock.timers.enable({ apis: ['setTimeout'] })
  session.user = { uid: 3 }
  const told = answerEnds([[403, 'password_change_required'], [403, 'two_factor_required'], [403, 'something_else']])
  const printing = printNext('front', [1], { print: async () => true })
  await inTurn([1, 2], async (times) => {
    assert.equal(await nowOf(printing), 'waits')
    assert.equal(told(), times)
    context.mock.timers.tick(3000)
  })
  assert.equal((await printing).name, 'Order 7')
  assert.equal(told(), 3)
})

test('station: logged out, it asks nothing until somebody is logged in, and then says it', async (context) => {
  context.mock.timers.enable({ apis: ['setTimeout'] })
  session.user = { uid: 3 }
  const told = answerEnds([[401, 'login_required'], 200])
  const printing = printNext('front', [1], { print: async () => true })
  await doTimes(5, async () => {
    assert.equal(await nowOf(printing), 'waits')
    assert.equal(session.user, null)
    assert.equal(told(), 1)
    context.mock.timers.tick(3000)
  })
  assert.equal(await nowOf(printing), 'waits')
  session.user = { uid: 3 }
  context.mock.timers.tick(3000)
  assert.equal((await printing).name, 'Order 7')
  assert.equal(told(), 2)
})

// A page whose frames are plain objects, and what is printed in one: `print` is what the browser does then. `say`: the browser
// says "afterprint" to the frame, or that the page lost the focus or got it back.
function pageWith(context, print = () => {}) {
  context.mock.timers.enable({ apis: ['setTimeout'] })
  const frames = []
  globalThis.window = new EventTarget()
  globalThis.document = {
    createElement: () => ({ contentWindow: Object.assign(new EventTarget(), { print }), remove: () => frames.splice(0) }),
    body: { appendChild: (frame) => frames.push(frame) },
  }
  const pass = (ms) => context.mock.timers.tick(ms)
  return {
    frames,
    pass,
    say: (name) => (name === 'afterprint' ? frames[0].contentWindow : globalThis.window).dispatchEvent(new Event(name)),
    load: () => {
      frames[0].onload()
      pass(200)
    },
  }
}

test('station: a PDF is printed once the browser says so, and until then its frame stays', async (context) => {
  let prints = 0
  const page = pageWith(context, () => (prints += 1))
  const printing = printPdf('the PDF')
  assert.equal(prints, 0)
  page.load()
  assert.equal(prints, 1)
  assert.equal(page.frames.length, 1)
  page.say('afterprint')
  assert.equal(await printing, true)
  assert.equal(page.frames.length, 0)
})

test('station: a browser that only takes the focus while it prints is done when it gives it back, however long that takes', async (context) => {
  const page = pageWith(context)
  const printing = printPdf('the PDF')
  page.load()
  page.say('focus') // without having lost it, that says nothing
  assert.equal(await nowOf(printing), 'waits')
  page.say('blur')
  page.pass(50000)
  assert.equal(await nowOf(printing), 'waits')
  page.say('focus')
  assert.equal(await nowOf(printing), true)
  const left = printPdf('the PDF') // the person went to another window and stays there
  page.load()
  page.say('blur')
  page.pass(59999)
  assert.equal(await nowOf(left), 'waits')
  page.pass(1)
  assert.equal(await nowOf(left), true)
})

test('station: a browser that says nothing at all counts as having printed after three seconds', async (context) => {
  const page = pageWith(context)
  const printing = printPdf('the PDF')
  page.pass(14000) // it took long to show, which is no reason to give up once it prints
  page.load()
  page.pass(2999)
  assert.equal(await nowOf(printing), 'waits')
  page.pass(1)
  assert.equal(await nowOf(printing), true)
})

test('station: a PDF that the browser does not show, or refuses to print, is not printed', async (context) => {
  let page = pageWith(context)
  const unseen = printPdf('the PDF') // its frame never loads
  page.pass(15000)
  assert.equal(await unseen, false)
  assert.equal(page.frames.length, 0)
  context.mock.timers.reset()
  page = pageWith(context, () => {
    throw new Error('not allowed')
  })
  const refused = printPdf('the PDF')
  page.load()
  assert.equal(await refused, false)
})

test('station: a document sent to a printer can be taken back from the message that says so', async () => {
  const asked = []
  globalThis.fetch = async (url, options) => {
    asked.push([url.replace(/^.*\/api/u, ''), JSON.parse(options.body)])
    return { ok: true, status: 200, json: async () => (url.endsWith('/print') ? { printer: 'Front desk', job: 12 } : { result: true }) }
  }
  await printOn('sale.order', [7], 3, { id: 4, on: false })
  assert.match(state.message.text, /^Sent to Front desk\. It prints once its machine is on\.$/u)
  assert.equal(asked.length, 1)
  await answer('undo')
  assert.equal(asked[1][0], '/models/ir.printer.job/call/take_back')
  assert.deepEqual(asked[1][1].ids, [12])
})
