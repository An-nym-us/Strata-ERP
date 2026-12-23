// The print helper's run (tools/print-helper): a job is asked for again while it prints, and that it was printed is said until
// the server has heard it, also when the run is stopped in that moment. The server is a small one of this test's, the print
// program Node itself.
import assert from 'node:assert/strict'
import { existsSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import { makeHelper, runHelper, stopHelper } from '../print-helper/print-helper.mjs'

// Runs the helper against a server where job 5 waits, until it is stopped: `ends` answers each call of end_claim with a status, or
// [status, code], and is given the helper; `logins` and `claims` do the same for the first calls of login and claim_job, those
// after them go well; `printers` are the lists of printers it is told, one after the other, the last one again; `program` is what the print program does, in JavaScript, where `go` is a file that is
// there from the second time on that the job is asked for again. Gives what the server was asked, and the run's exit code.
async function run(context, { ends = () => 200, logins = [], claims = [], printers = [[1]], program = '' }) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-print-test-'))
  const go = join(folder, 'go')
  const asked = []
  const jobs = [5]
  let helper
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
    asked.push([name, ...(name.endsWith('_claim') ? JSON.parse(body).args.slice(1) : name === 'claim_job' ? JSON.parse(body).ids : [])].join(' '))
    const answer = answers.get(name)
    if (typeof answer !== 'function') {
      response.writeHead(404)
      return response.end()
    }
    const said = name === 'end_claim' ? ends(helper) : name === 'login' ? logins.shift() : name === 'claim_job' ? claims.shift() : 200
    const [status, code = ''] = [said ?? 200].flat()
    response.writeHead(status, { 'Content-Type': 'application/json', ...(name === 'login' ? { 'Set-Cookie': 'session_id=one; Path=/' } : {}) })
    return response.end(JSON.stringify(status === 200 ? answer() : { error: { code } }))
  })
  await new Promise((up) => server.listen(0, '127.0.0.1', up))
  context.after(() => {
    server.closeAllConnections()
    server.close()
    rmSync(folder, { recursive: true, force: true })
  })
  context.mock.method(console, 'log', () => {})
  const problems = context.mock.method(console, 'error', () => {})
  helper = makeHelper({
    server: `http://127.0.0.1:${server.address().port}`,
    login: 'station',
    password: 'made up',
    printProgram: { executable: process.execPath, argumentsBeforeFile: ['-e', `const go = ${JSON.stringify(go)}; ${program}`] },
  })
  Object.assign(helper, { askEvery: 1, renewEvery: 1, lastWordWithin: 24 * 3600 * 1000, temporaryFolder: folder }) // however slow the computer is
  const exitCode = await runHelper(helper)
  assert.deepEqual(readdirSync(folder).filter((name) => name.endsWith('.pdf')), []) // no document stays behind
  return { asked, exitCode, waited: existsSync(go), told: asked.filter((one) => one === 'end_claim true').length, problems: problems.mock.calls.map((call) => call.arguments[0]) }
}

test('print helper: a job is asked for again before it is printed and while it is, and then said to be printed', async (context) => {
  const waits = "const { existsSync } = require('node:fs'); const look = () => existsSync(go) || setTimeout(look, 5); look()"
  const { asked, exitCode, waited, problems } = await run(context, { ends: () => 200, program: waits })
  assert.equal(exitCode, 0)
  assert.ok(waited)
  assert.deepEqual(problems, [])
  const once = asked.filter((one, at) => one !== asked[at - 1]) // how often it is asked for again is a matter of time
  assert.deepEqual(once, ['login', 'session', 'search', 'claim_job 1', 'read', 'renew_claim', 'end_claim true', 'claim_job 1'])
})

test('print helper: that a job was printed is said until the server hears it, or refuses it for good', async (context) => {
  for (const last of [200, 403, 404, 422]) {
    const answers = [503, 409, 500, 429, [403, 'password_change_required'], last]
    const { told, problems } = await run(context, { ends: () => answers.shift() })
    assert.equal(told, 6)
    assert.equal(problems.filter((line) => line.includes('It is told again')).length, 5)
    assert.equal(problems.filter((line) => line.includes('It may print again')).length, last === 200 ? 0 : 1)
    context.mock.restoreAll()
  }
})

test('print helper: one that is stopped just after it printed says so once more, and takes no other job', async (context) => {
  for (const last of [200, 503]) {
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
  }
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
  for (const one of cases) {
    const { told, exitCode, problems } = await run(context, one)
    assert.equal(exitCode, 1)
    assert.equal(told, 1)
    assert.match(problems[0], /^Job 5 was printed but the server was not told so: .*[^.]\. It may print again\.$/)
    assert.equal(problems.length, 2) // and why it ends
    context.mock.restoreAll()
  }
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
