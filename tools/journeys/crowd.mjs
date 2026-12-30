// What screens that follow others cost: pretends to be many people with a screen open each, while a few save, and says how long a save
// takes without and with them, how long it is until a change shows, and how busy the server is. Nothing calls it: it is run by hand.
//
//   node tools/journeys/crowd.mjs <build folder> --db "postgres:..." [--people 5000] [--seconds 60]   (a database that may be filled)
import { spawn } from 'node:child_process'
import { randomBytes } from 'node:crypto'
import { Agent, request } from 'node:http'
import { createServer } from 'node:net'
import { cpus, setPriority } from 'node:os'
import { monitorEventLoopDelay } from 'node:perf_hooks'
import { resolve } from 'node:path'

import { inTurn, untilGiven } from '../../client/src/shared/in-turn.js'
import { firstLoginCode } from '../lib.mjs'

const given = (name, other) => (process.argv.includes(name) ? process.argv[process.argv.indexOf(name) + 1] : other)
const built = resolve(process.argv[2])
const people = Number(given('--people', 5000))
const seconds = Number(given('--seconds', 60))
const savers = Number(given('--savers', 4)) // each saves a contact twice a second
const LOGINS = 40 // the people share these: logging thousands in would measure the hashing of passwords

const wait = (time) => new Promise((done) => {
  setTimeout(done, time)
})
const port = await new Promise((done) => {
  const server = createServer().listen(0, '127.0.0.1', () => {
    const { port: free } = server.address()
    server.close(() => done(free))
  })
})
const server = spawn(resolve(built, process.platform === 'win32' ? 'strata.exe' : 'strata'), ['serve', resolve(built, 'apps'), '--apps-trust-folder', '--allow-unsafe-start', '--install', 'contacts,sale', '--port', String(port), '--db', given('--db')], { cwd: built, stdio: ['ignore', 'pipe', 'ignore'] })
let said = ''
server.stdout.on('data', (text) => {
  said += text
})
process.on('exit', () => server.kill())
setPriority(server.pid, -7) // ahead of whatever else the computer does, as on a server of its own
setPriority(-7)

const agent = new Agent({ keepAlive: true, maxSockets: Infinity })
const ask = (who, path, body) =>
  new Promise((done, fail) => {
    const text = JSON.stringify(body || {})
    const call = request({ port, host: '127.0.0.1', localAddress: who.from, agent, method: 'POST', path: `/api${path}`, headers: { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(text), Cookie: who.cookie || '' } }, (answer) => {
      const parts = []
      answer.on('data', (part) => parts.push(part))
      answer.on('end', () => {
        const cookie = (answer.headers['set-cookie'] || []).map((one) => one.split(';')[0]).find((one) => one.startsWith('session_id='))
        who.cookie = cookie || who.cookie
        const content = JSON.parse(Buffer.concat(parts).toString())
        if (answer.statusCode < 400) {
          done(content)
        } else {
          fail(new Error(`${path}: ${answer.statusCode} ${JSON.stringify(content).slice(0, 200)}`))
        }
      })
    })
    call.on('error', (problem) => (problem.code === 'ECONNRESET' && call.reusedSocket ? ask(who, path, body).then(done, fail) : fail(problem))) // closed at that moment: a browser asks again too
    call.end(text)
  })

const inOrder = (times) => [...times].sort((a, b) => a - b)
const share = (times, part) => (times.length ? inOrder(times)[Math.min(times.length - 1, Math.floor(times.length * part))].toFixed(1) : '-')
const told = (times) => `half under ${share(times, 0.5)} ms, 95 of 100 under ${share(times, 0.95)} ms, the slowest ${share(times, 1)} ms`

// Saves ten times a second by four people, for `time` milliseconds; gives how long each took.
const savedAt = new Map()
let number = 0
async function saveFor(time, writers, ids) {
  const took = []
  const until = Date.now() + time
  const saveAgain = async (who) => {
    if (Date.now() >= until) {
      return true
    }
    const id = ids[(number += 1) % ids.length]
    const phone = `n ${number}`
    const began = performance.now()
    await ask(who, '/models/res.partner/write', { ids: [id], values: { phone } })
    took.push(performance.now() - began)
    savedAt.set(phone, Date.now())
    await wait(400)
    return false
  }
  await Promise.all([wait(time), ...writers.map((who) => untilGiven(() => saveAgain(who)))])
  return took
}

// One person's screen: a page of contacts and their number, as the list asks for them, or one contact's form.
async function sit(who, at, ids, seen, isOver) {
  const fields = ['name', 'email', 'phone']
  const first = (at * 7) % (ids.length - 80)
  const asked = at % 5
    ? [{ model: 'res.partner', action: 'search', body: { domain: [['id', '>=', ids[first]]], limit: 80, order: 'id', fields } }, { model: 'res.partner', action: 'count', body: { domain: [['id', '>=', ids[first]]] } }]
    : [{ model: 'res.partner', action: 'read', body: { ids: [ids[first]], fields } }]
  await wait(Math.random() * 10000)
  const shown = new Map() // the number each contact was last seen with
  const questions = await inTurn(asked, async (question) => {
    const { live, records } = await ask(who, `/models/${question.model}/${question.action}`, { ...question.body, live: true })
    const seenNow = records || []
    seenNow.forEach(({ id, phone }) => shown.set(id, phone))
    return { ...question, basis: live }
  })
  await wait(Math.random() * 4000)
  const lookAgain = async () => {
    if (isOver()) {
      return true
    }
    const began = performance.now()
    const got = await ask(who, '/live', { questions, ...(at % 5 ? {} : { open: { model: 'res.partner', id: ids[first] } }) })
    seen.looks.push(performance.now() - began)
    if (got.later) {
      seen.later += 1
      await wait(got.wait)
      return false
    }
    got.answers.forEach((answer, which) => {
      questions[which].basis = answer.basis
      for (const { id, phone } of (answer.answer && answer.answer.records) || []) {
        if (phone !== shown.get(id) && savedAt.has(phone)) {
          seen.late.push(Date.now() - savedAt.get(phone))
        }
        shown.set(id, phone)
      }
    })
    await wait(got.wait)
    return false
  }
  await untilGiven(lookAgain)
}

// One of the logins the people share, with a role that may save contacts; made by `boss`, whose password is `own`.
async function makeLogin({ boss, own, group }, at) {
  const first = randomBytes(12).toString('hex')
  const { id } = await ask(boss, '/models/res.users/create', { values: { name: `Crowd ${at}`, login: `crowd${at}`, group_ids: group } })
  await ask(boss, '/session/password/give', { id, new: first, password: own })
  const who = {}
  await ask(who, '/session/login', { login: `crowd${at}`, password: first })
  await ask(who, '/session/password', { new: randomBytes(12).toString('hex') })
  return who
}

try {
  let tries = 0
  await untilGiven(async () => {
    const up = await ask({}, '/session/login', {}).then(() => true, (problem) => problem.code !== 'ECONNREFUSED')
    if ((up && firstLoginCode(said)) || tries > 300) {
      return true
    }
    tries += 1
    return wait(200)
  })
  const boss = {}
  const own = randomBytes(12).toString('hex')
  await ask(boss, '/session/login', { login: 'admin', password: firstLoginCode(said) })
  await ask(boss, '/session/password', { new: own })
  const made = await inTurn([0, 2500, 5000, 7500], (at) => ask(boss, '/models/res.partner/create', { values: Array.from({ length: 2500 }, (_, one) => ({ name: `Crowd ${at + one}`, email: `c${at + one}@example.com` })) }))
  const all = made.flatMap(({ ids }) => ids)
  const group = (await ask(boss, '/models/res.groups/search', { domain: [['full_name', '=', 'Sales / Administrator']] })).ids
  const logins = await inTurn(Array(LOGINS).keys(), (at) => makeLogin({ boss, own, group }, at))
  const writers = logins.slice(0, savers)
  await saveFor(3000, writers, all) // warm
  const alone = await saveFor(15000, writers, all)
  console.log(`a save with nobody looking: ${told(alone)} (${alone.length} saves)`)

  const seen = { looks: [], late: [], later: 0 }
  let over = false
  let failed = 0
  let problem = ''
  const everyone = Array.from({ length: people }, (_, at) => sit({ ...logins[at % LOGINS], from: `127.0.0.${2 + (at % 50)}` }, at, all, seen, () => over).catch((error) => {
    failed += 1
    problem = error.message
  }))
  await wait(15000) // until all have sat down
  const [before, began] = [seen.looks.length, Date.now()]
  seen.late = []
  const loop = monitorEventLoopDelay({ resolution: 5 })
  loop.enable()
  const among = await saveFor(seconds * 1000, writers, all)
  console.log(`this program itself was held up for at most ${(loop.max / 1e6).toFixed(0)} ms; 95 of 100 under ${(loop.percentile(95) / 1e6).toFixed(0)} ms; ${cpus().length} cores`)
  const looks = seen.looks.slice(before)
  const time = (Date.now() - began) / 1000
  console.log(`a save with ${people} people looking: ${told(among)} (${among.length} saves)`)
  console.log(`${Math.round(looks.length / time)} looks a second (${seen.later} told to come again); one takes: ${told(looks)}`)
  console.log(`a change shows after: ${told(seen.late)} (seen ${seen.late.length} times)`)
  over = true
  await Promise.race([Promise.all(everyone), wait(8000)])
  if (failed) {
    console.log(`${failed} people stopped: ${problem}`)
  }
} finally {
  server.kill()
}
process.exit(0)
