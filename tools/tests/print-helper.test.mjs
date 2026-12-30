// The print helper's run (tools/print-helper): a job is asked for again while it prints, and that it was printed is said until
// the server has heard it, also when the run is stopped in that moment. The server is a small one of this test's, the print
// program Node itself.
import assert from 'node:assert/strict'
import { existsSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { hasEveryRight, makeHelper, runHelper, stopHelper } from '../print-helper/print-helper.mjs'

// The first session of a run, which is over from `end()` on: what is asked with it then is refused, the first three together, so
// that several requests of the helper hear of it at once. `refuses` says whether it did so with a request.
function firstSession() {
  let isOver = false
  const refused = []
  return {
    refused,
    end() {
      isOver = true
    },
    refuses(request, response) {
      if (!isOver || request.headers.cookie !== 'session_id=1') {
        return false
      }
      refused.push(response)
      if (refused.length >= 3) {
        refused.filter((one) => !one.writableEnded).forEach((one) => one.writeHead(401).end())
      }
      return true
    },
  }
}

// Runs the helper against a server where job 5 waits, until it is stopped: `ends` answers each call of end_claim with a status, or
// [status, code], and is given the helper; `logins` and `claims` do the same for the first calls of login and claim_job, those
// after them go well; with `sessionEnds` the first session is over once the job was asked for again; `printers` are the lists of printers it is told, one after the other, the last one again; `program` is what the print program does, in JavaScript, where `go` is a file that is
// there from the second time on that the job is asked for again. Gives what the server was asked, and the run's exit code.
async function run(context, { ends = () => 200, logins = [], claims = [], printers = [[1]], program = '', sessionEnds = false }) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-print-test-'))
  const go = join(folder, 'go')
  const asked = []
  const jobs = [5]
  const session = firstSession()
  const helper = makeHelper({
    login: 'station',
    password: 'made up',
    printProgram: { executable: process.execPath, argumentsBeforeFile: ['-e', `const go = ${JSON.stringify(go)}; ${program}`] },
  })
  // By name in a Map: a name nobody answers to calls nothing.
  const answers = new Map(Object.entries({
    login: () => ({}),
    session: () => ({ uid: 3 }),
    search: () => ({ records: (printers.length > 1 ? printers.shift() : printers[0]).map((id) => ({ id })) }),
    claim_job: () => {
      if (!jobs.length) {
        setImmediate(stopHelper, helper) // nothing is left to do
      }
      return { result: jobs.splice(0, 1) }
    },
    read: () => ({ records: [{ id: 5, document_id: { id: 9 } }] }),
    renew_claim: () => {
      if (sessionEnds) {
        session.end()
      }
      if (asked.filter((one) => one.startsWith('renew_claim')).length === 2) {
        writeFileSync(go, '')
      }
      return { result: true }
    },
    end_claim: () => ({ result: true }),
  }))
  const server = createServer(async (request, response) => {
    let body = ''
    for await (const piece of request) {
      body += piece
    }
    const name = request.url.split('/').at(-1)
    if (name === 'content') {
      return response.end('%PDF-1.7')
    }
    if (session.refuses(request, response)) {
      return response
    }
    asked.push([name, ...(name.endsWith('_claim') ? JSON.parse(body).args.slice(1) : name === 'claim_job' ? JSON.parse(body).ids : [])].join(' '))
    const answer = answers.get(name)
    if (typeof answer !== 'function') {
      response.writeHead(404)
      return response.end()
    }
    const said = name === 'end_claim' ? ends(helper) : name === 'login' ? logins.shift() : name === 'claim_job' ? claims.shift() : 200
    const [status, code = ''] = [said ?? 200].flat()
    response.writeHead(status, { 'Content-Type': 'application/json', ...(name === 'login' ? { 'Set-Cookie': `session_id=${asked.filter((one) => one === 'login').length}; Path=/` } : {}) })
    return response.end(JSON.stringify(status === 200 ? answer() : { error: { code } }))
  })
  await new Promise((up) => {
    server.listen(0, '127.0.0.1', up)
  })
  context.after(() => {
    server.closeAllConnections()
    server.close()
    rmSync(folder, { recursive: true, force: true })
  })
  context.mock.method(console, 'log', () => {})
  const problems = context.mock.method(console, 'error', () => {})
  Object.assign(helper, { server: `http://127.0.0.1:${server.address().port}`, askEvery: 1, renewEvery: 1, lastWordWithin: 24 * 3600 * 1000, temporaryFolder: folder }) // however slow the computer is
  const exitCode = await runHelper(helper)
  assert.deepEqual(readdirSync(folder).filter((name) => name.endsWith('.pdf')), []) // no document stays behind
  return { asked, exitCode, refused: session.refused.length, waited: existsSync(go), told: asked.filter((one) => one === 'end_claim true').length, problems: problems.mock.calls.map((call) => call.arguments[0]) }
}

// A print program that goes on until the job was asked for again.
const waits = "const { existsSync } = require('node:fs'); const look = () => existsSync(go) || setTimeout(look, 5); look()"

test('print helper: a job is asked for again before it is printed and while it is, and then said to be printed', async (context) => {
  const { asked, exitCode, waited, problems } = await run(context, { ends: () => 200, program: waits })
  assert.equal(exitCode, 0)
  assert.ok(waited)
  assert.deepEqual(problems, [])
  const once = asked.filter((one, at) => one !== asked[at - 1]) // how often it is asked for again is a matter of time
  assert.deepEqual(once, ['login', 'session', 'search', 'claim_job 1', 'read', 'renew_claim', 'end_claim true', 'claim_job 1'])
})

test('print helper: a session that ends while a document prints is made anew once, however many requests were refused with it', async (context) => {
  const { asked, refused, told, exitCode, problems } = await run(context, { program: waits, sessionEnds: true })
  assert.ok(refused >= 3)
  assert.equal(asked.filter((one) => one === 'login').length, 2)
  assert.deepEqual([told, exitCode, problems], [1, 0, []])
})

test('print helper: that a job was printed is said until the server hears it, or refuses it for good', async (context) => {
  await inTurn([200, 403, 404, 422], async (last) => {
    const answers = [503, 409, 500, 429, [403, 'password_change_required'], last]
    const { told, problems } = await run(context, { ends: () => answers.shift() })
    assert.equal(told, 6)
    assert.equal(problems.filter((line) => line.includes('It is told again')).length, 5)
    assert.equal(problems.filter((line) => line.includes('It may print again')).length, last === 200 ? 0 : 1)
    context.mock.restoreAll()
  })
})

test('print helper: one that is stopped just after it printed says so once more, and takes no other job', async (context) => {
  await inTurn([200, 503], async (last) => {
    const answers = [503, last]
    const { asked, told, exitCode } = await run(context, {
      ends: (helper) => {
        stopHelper(helper)
        return answers.shift()
      },
    })
    assert.equal(exitCode, 0)
    assert.equal(told, 2)
    assert.equal(asked.at(-1), 'end_claim true')
    assert.equal(asked.filter((one) => one.startsWith('claim_job')).length, 1)
    context.mock.restoreAll()
  })
})

test('print helper: a job that did not print is given back once', async (context) => {
  const { asked, told } = await run(context, { ends: () => 503, program: 'process.exit(1)' })
  assert.equal(told, 0)
  assert.equal(asked.filter((one) => one === 'end_claim false').length, 1)
})

test('print helper: an account that cannot log in any more ends the run, and a document that printed is named, as it may print again', async (context) => {
  const cases = [
    { ends: () => 401, logins: [200, 401] }, // another password, or archived: its sessions are over
    { ends: () => 401, logins: [200, 403] },
    { ends: () => 401, logins: [200, [401, 'code_required']] }, // two-factor sign-in
    { ends: () => [403, 'two_factor_required'] },
  ]
  await inTurn(cases, async (one) => {
    const { told, exitCode, problems } = await run(context, one)
    assert.equal(exitCode, 1)
    assert.equal(told, 1)
    assert.match(problems[0], /^Job 5 was printed but the server was not told so: .*[^.]\. It may print again\.$/u)
    assert.equal(problems.length, 2) // and why it ends
    context.mock.restoreAll()
  })
  // One that did not print is not said to have.
  const { problems } = await run(context, { ends: () => [403, 'two_factor_required'], program: 'process.exit(1)' })
  assert.ok(problems.every((line) => !line.includes('It may print again')))
})

test('print helper: refused for one printer that is gone it goes on with the others, and with none it looks for them again', async (context) => {
  const claimed = ({ asked }) => asked.filter((one) => one === 'search' || one.startsWith('claim_job')).slice(0, 4)
  const gone = await run(context, { claims: [403], printers: [[1, 2], [2]] })
  assert.deepEqual(claimed(gone), ['search', 'claim_job 1 2', 'search', 'claim_job 2'])
  assert.equal(gone.told, 1)
  context.mock.restoreAll()
  const none = await run(context, { claims: [403], printers: [[1], [], [], [3]] })
  assert.equal(none.asked.filter((one) => one === 'search').length, 4)
  assert.equal(none.problems.filter((line) => line.includes('any more')).length, 1)
  assert.equal(none.told, 1)
  context.mock.restoreAll()
  const busy = await run(context, { claims: [503], printers: [[1], [2]] }) // not about the printers
  assert.deepEqual(claimed(busy), ['search', 'claim_job 1', 'claim_job 1', 'claim_job 1'])
})

test('print helper: the program that prints is told nothing of what the helper knows of Strata', async (context) => {
  process.env.STRATA_PRINT_PASSWORD = 'made up'
  process.env.STRATA_SERVER = 'https://made.up'
  context.after(() => {
    delete process.env.STRATA_PRINT_PASSWORD
    delete process.env.STRATA_SERVER
  })
  const { told } = await run(context, { program: "process.exit(Object.keys(process.env).some((name) => name.startsWith('STRATA_')) || !process.env.PATH ? 1 : 0)" })
  assert.equal(told, 1)
})

test('print helper: it knows when it runs with every right on its machine', async () => {
  assert.equal(await hasEveryRight({ platform: 'linux', uid: 0 }), true)
  assert.equal(await hasEveryRight({ platform: 'linux', uid: 1000 }), false)
  const levels = { 8192: false, 12288: true, 16384: true, 122880: false }
  await Promise.all(Object.entries(levels).map(async ([level, every]) => {
    assert.equal(await hasEveryRight({ platform: 'win32', run: async () => ({ stdout: `"Everyone","Well-known group","S-1-1-0",""\r\n"Level","Label","S-1-16-${level}",""\r\n` }) }), every)
  }))
  const fails = async () => {
    throw new Error('not there')
  }
  assert.equal(await hasEveryRight({ platform: 'win32', run: fails }), false)
})
