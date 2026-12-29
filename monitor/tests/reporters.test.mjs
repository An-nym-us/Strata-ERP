// Under which names a report key may report, how often it may ask, and what a report can make the hub keep.
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { request as httpRequest } from 'node:http'
import { connect } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import { createHubServer } from '../hub.mjs'
import { MOST_DATABASES, readMonitorConfiguration, reportedName } from '../src/config.mjs'
import { hashPassword } from '../src/keys.mjs'
import { REPORT_LIMIT_BYTES, reportValidationError } from '../src/report.mjs'
import { BYTES_PER_NAME, LEAST_NAMES_COUNTED, REFUSED_NAMES_SAID, REQUESTS_PER_NAME, createReporters } from '../src/reporters.mjs'
import { ROLLUP_ROUTE_LIMIT, aggregateSamples } from '../src/rollup.mjs'
import { TEST_KEY, makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { doTimes, rememberValues } from '../../client/tests/waiting.js'

const KEY = 'erp-1-key-0123456789-abcdefghijklmnopqrstuv'
const OTHER = 'erp-2-key-0123456789-abcdefghijklmnopqrstuv'

// Reads a configuration whose key files are erp.key and other.key.
function configured(lines) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-reporters-'))
  try {
    writeFileSync(join(folder, 'erp.key'), `${KEY}\n`, 'utf8')
    writeFileSync(join(folder, 'other.key'), OTHER, 'utf8')
    writeFileSync(join(folder, 'monitor.conf'), ['[options]', ...lines].join('\n'), 'utf8')
    return readMonitorConfiguration(join(folder, 'monitor.conf'))
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
}

const reportAs = (server) => ({ ...sampleStrataReport(), server })

test('a server reports for itself and the databases written down for it, and for nothing else', async () => {
  const { reportKeys } = configured(['[server:erp]', 'key_file = erp.key', 'databases = acme, shop', '[server:erp.eu]', 'key_file = other.key'])
  assert.deepEqual([...reportKeys], [['erp', KEY], ['erp.acme', KEY], ['erp.shop', KEY], ['erp.eu', OTHER]])
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys, clock: () => new Date('2026-01-01T00:00:10Z') })
  const said = []
  const putBack = rememberValues(console, 'error')
  console.error = (line) => said.push(line)
  try {
    const strangers = [['erp.invented1', KEY], ['erp.invented2', KEY], ['erp.eu', KEY], ['acme', KEY], ['erp', OTHER], ['erp.eu.acme', OTHER]]
    const refused = await inTurn(strangers, ([name, key]) => postReport(running.port, reportAs(name), key))
    assert.deepEqual(refused.map((answer) => answer.status), Array(6).fill(403))
    assert.equal(new Set(refused.map((answer) => answer.body)).size, 1) // no word of which names there are
    assert.equal(running.store.reports.length, 0)
    assert.deepEqual(said.map((line) => /"(.*?)"/u.exec(line)[1]), ['erp.invented1', 'erp.invented2', 'erp.eu', 'acme', 'erp', 'erp.eu.acme'])
    assert.match(said[0], /"erp\.invented1" was refused/u)
    await inTurn(['erp', 'erp.acme', 'erp.shop'], async (name) => {
      assert.equal((await postReport(running.port, reportAs(name), KEY)).status, 204, name)
    })
    assert.deepEqual(running.store.reports.map((report) => report.name), ['erp', 'erp.acme', 'erp.shop'])
  } finally {
    putBack()
    await running.close()
  }
})

test('servers that share one key may each report', async () => {
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: new Map([['strata-1', KEY], ['strata-2', KEY]]) })
  try {
    assert.equal((await postReport(running.port, reportAs('strata-1'), KEY)).status, 204)
    assert.equal((await postReport(running.port, reportAs('strata-2'), KEY)).status, 204)
  } finally {
    await running.close()
  }
})

test('databases are names, given once, and only so many', () => {
  const server = (databases) => ['[server:erp]', 'key_file = erp.key', `databases = ${databases}`]
  assert.equal(configured(server('')).reportKeys.size, 1)
  const most = Array.from({ length: MOST_DATABASES }, (_, index) => `db${index}`)
  assert.equal(configured(server(most.join(','))).reportKeys.size, MOST_DATABASES + 1)
  assert.throws(() => configured(server([...most, 'more'].join(','))), /databases must be at most 200/u)
  for (const wrong of ['*', 'acme,', 'a b', 'a/b', '..', 'x'.repeat(65)]) {
    assert.throws(() => configured(server(wrong)), /database ".*" must be 1 to 64 letters/u, wrong)
  }
  assert.throws(() => configured(server('acme, acme')), /"erp\.acme" is given more than once/u)
  assert.throws(() => configured([...server('eu'), '[server:erp.eu]', 'key_file = other.key']), /"erp\.eu" is given more than once/u)
  assert.throws(() => configured([...server('eu'), '[watch:erp.eu]', 'user = x', 'password_file = erp.key']), /both a watch and a server/u)
})

test('a database is known by the name Strata reports it under, also where both names are long', () => {
  assert.equal(reportedName('erp', 'acme'), 'erp.acme')
  for (const length of [40, 62, 63]) { // the same as ReportedName in src/server/MonitorReport.cpp
    const name = reportedName('s'.repeat(30), 'd'.repeat(length))
    assert.equal(name, `${'s'.repeat(Math.min(30, 63 - Math.min(length, 62)))}.${'d'.repeat(Math.min(length, 62))}`)
    assert.ok(name.length <= 64)
  }
  const long = 'd'.repeat(62)
  assert.deepEqual([...configured(['[server:erp]', 'key_file = erp.key', `databases = ${long}`]).reportKeys.keys()], ['erp', `e.${long}`])
})

test('proxy_from names the proxies, or nobody', () => {
  assert.deepEqual(configured([]).proxies.entries, [])
  assert.deepEqual(configured(['proxy_from = 127.0.0.1, 10.0.0.0/28']).proxies.entries, ['127.0.0.1', '10.0.0.0/28'])
  assert.throws(() => configured(['proxy_from = 0.0.0.0/0']), /line 2: proxy_from: "0\.0\.0\.0\/0" is not a proxy's address/u)
})

test('the hub serves with the keys, viewers and proxies of monitor.conf', async () => {
  const stored = hashPassword('a long password for ana')
  const config = configured(['silent_after = 7', 'proxy_from = 127.0.0.1', '[server:erp]', 'key_file = erp.key', 'databases = acme', '[viewer:ana]', `password_hash = ${stored}`])
  const server = createHubServer({ config, store: makeStubStore() })
  await new Promise((done) => {
    server.listen(0, '127.0.0.1', done)
  })
  const { port } = server.address()
  try {
    assert.equal((await postReport(port, reportAs('erp.acme'), KEY)).status, 204)
    const body = JSON.stringify({ login: 'ana', password: 'a long password for ana' })
    const right = await rawRequest({ port, method: 'POST', path: '/login', headers: { Host: 'localhost', 'Content-Type': 'application/json' }, body })
    assert.equal(right.status, 204)
    assert.match(right.headers['set-cookie'][0], /; Secure$/u) // from a named proxy
    const seen = await rawRequest({ port, path: '/api/overview', headers: { Cookie: right.headers['set-cookie'][0].split(';')[0] } })
    assert.equal(JSON.parse(seen.body).silent_after_seconds, 7)
  } finally {
    await new Promise((done) => {
      server.close(done)
      server.closeAllConnections()
    })
  }
})

test('a hub without servers or viewers says so, and shows its page to nobody', async () => {
  const said = []
  const {log} = console
  console.log = (line) => said.push(line)
  try {
    createHubServer({ config: configured([]), store: makeStubStore() })
  } finally {
    console.log = log
  }
  assert.match(said.join('\n'), /no Strata server can report\n.*nobody can see the page/u)
})

test('one key asks only so often a second, for no fewer names than a front door has, and other keys are not slowed by it', () => {
  let now = Date.parse('2026-01-01T00:00:00Z')
  const reporters = createReporters(new Map([['erp-1', KEY], ['erp-2', OTHER]]), { clock: () => now, say: () => {} })
  const [one, other] = [KEY, OTHER].map((key) => reporters.holderOf({ headers: { authorization: `Bearer ${key}` } }))
  const waits = (count) => Array.from({ length: count }, () => reporters.waitOf(one)).filter((wait) => wait > 0)
  const most = LEAST_NAMES_COUNTED * REQUESTS_PER_NAME
  assert.equal(LEAST_NAMES_COUNTED, 201)
  assert.deepEqual(waits(most), [])
  assert.deepEqual(waits(1), [1])
  assert.equal(reporters.waitOf(other), 0)
  now += 999
  assert.deepEqual(waits(1), [1])
  now += 1
  assert.deepEqual(waits(most + 1), [1])
  now -= 3600 * 1000 // the clock was set back
  assert.deepEqual(waits(1), [])
  const many = createReporters(new Map(Array.from({ length: 300 }, (_, index) => [`erp-${index}`, KEY])), { clock: () => now, say: () => {} })
  const holder = many.holderOf({ headers: { authorization: `Bearer ${KEY}` } })
  assert.equal(Array.from({ length: 300 * REQUESTS_PER_NAME }, () => many.waitOf(holder)).at(-1), 0)
})

test('databases that monitor.conf does not list cost the listed ones no report, and each is said once, up to a number', async () => {
  let now = Date.parse('2026-01-01T00:00:00Z')
  const said = []
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: new Map([['erp', KEY], ['erp.d0', KEY]]), clock: () => new Date(now), say: (line) => said.push(line) })
  try {
    await doTimes(3, async () => {
      const answers = await doTimes(REFUSED_NAMES_SAID + 5, (index) => postReport(running.port, reportAs(`erp.d${REFUSED_NAMES_SAID + 4 - index}`), KEY))
      assert.deepEqual(answers.map(({ status }) => status), [...Array(REFUSED_NAMES_SAID + 4).fill(403), 204]) // the listed one comes last
      now += 1000
    })
    assert.equal(said.length, REFUSED_NAMES_SAID)
    assert.equal(new Set(said).size, REFUSED_NAMES_SAID)
    assert.deepEqual(said.filter((line) => line.endsWith('no more names of this key are said')), [said.at(-1)])
  } finally {
    await running.close()
  }
})

test('a name and a key have only so many bytes a minute, whatever the reports hold', async () => {
  let now = Date.parse('2026-01-01T00:00:00Z')
  const reporters = createReporters(new Map([['erp', KEY], ['shop', KEY]]), { clock: () => now, say: () => {} })
  const holder = reporters.holderOf({ headers: { authorization: `Bearer ${KEY}` } })
  assert.equal(reporters.waitOfName('erp', BYTES_PER_NAME), 0)
  assert.equal(reporters.waitOfName('erp', 1), 60)
  assert.equal(reporters.waitOfName('shop', 1), 0)
  reporters.countBytes(holder, (LEAST_NAMES_COUNTED * BYTES_PER_NAME) - 1)
  assert.equal(reporters.waitOf(holder), 0)
  reporters.countBytes(holder, 1)
  now += 10 * 1000
  assert.equal(reporters.waitOf(holder), 50)
  now += 50 * 1000
  assert.equal(reporters.waitOf(holder), 0)
  assert.equal(reporters.waitOfName('erp', 1), 0)

  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: new Map([['erp', KEY]]), clock: () => new Date(now) })
  try {
    const large = { ...reportAs('erp'), requests: { ...sampleStrataReport().requests, by_route: Array.from({ length: 50 }, (_, index) => ({ route: `/${index}/${'x'.repeat(190)}`, count: 1, p50_ms: 1, p95_ms: 1, p99_ms: 1 })) } }
    const size = JSON.stringify(large).length
    const answers = await doTimes(Math.ceil(BYTES_PER_NAME / size) + 1, async () => {
      const answer = await postReport(running.port, large, KEY)
      now += 500
      return answer
    })
    assert.equal(answers.filter((answer) => answer.status === 204).length, Math.floor(BYTES_PER_NAME / size))
    assert.equal(answers.at(-1).status, 429)
    assert.ok(Number(answers.at(-1).headers['retry-after']) > 1)
  } finally {
    await running.close()
  }
})

test('a key is asked for before its body, and so is a too busy one', async () => {
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: new Map([['erp-1', KEY]]) })
  const send = (key) => new Promise((done, failed) => {
    const asked = httpRequest({ host: '127.0.0.1', port: running.port, method: 'POST', path: '/report', headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${key}`, Expect: '100-continue', 'Transfer-Encoding': 'chunked' } })
    let isAsked = false
    asked.on('continue', () => {
      isAsked = true
      asked.end(JSON.stringify(sampleStrataReport()))
    })
    asked.on('response', (response) => {
      response.resume()
      done({ status: response.statusCode, isAsked })
      asked.destroy()
    })
    asked.on('error', failed)
    asked.flushHeaders()
  })
  try {
    assert.deepEqual(await send(OTHER), { status: 403, isAsked: false }) // the answer cannot be lost behind a body
    assert.deepEqual(await send(KEY), { status: 204, isAsked: true })
  } finally {
    await running.close()
  }
})

test('a key that asks too often or sends too much has to wait before its body is read, also when no body was a report', async () => {
  // Sends as many requests as the key may make behind one another, and one more once they are answered. Gives every answer.
  const answersOf = async (count, clock) => {
    const running = await startMonitorServer({ reportKeys: new Map([['erp-1', KEY]]), clock })
    try {
      const socket = connect({ port: running.port, host: '127.0.0.1' })
      const over = new Promise((done, failed) => {
        socket.on('close', done).on('error', failed)
      })
      let text = ''
      const answers = () => text.split(/(?=HTTP\/1\.1 )/u)
      const head = `POST /report HTTP/1.1\r\nHost: a\r\nContent-Type: application/json\r\nAuthorization: Bearer ${KEY}\r\nContent-Length: 1\r\n\r\n`
      const request = Buffer.concat([Buffer.from(head), Buffer.from([0xff])]) // no UTF-8
      const answered = new Promise((done) => {
        socket.on('data', (chunk) => {
          text += chunk
          if (text.endsWith('}') && answers().length === count) {
            done()
          }
        })
      })
      socket.write(Buffer.concat(Array(count).fill(request)))
      await Promise.race([answered, over])
      socket.write(request)
      await over // the hub ends it with the refusal
      return answers()
    } finally {
      await running.close()
    }
  }
  const check = async (count, clock, wait) => {
    const answers = await answersOf(count, clock)
    assert.deepEqual([...new Set(answers.slice(0, count).map((answer) => answer.slice(9, 12)))], ['400'])
    assert.equal(answers.length, count + 1)
    assert.match(answers.at(-1), /^HTTP\/1\.1 429 [^]*Connection: close/iu)
    assert.match(answers.at(-1), wait)
  }
  const start = Date.parse('2026-01-01T00:00:00Z')
  await check(LEAST_NAMES_COUNTED * REQUESTS_PER_NAME, () => new Date(start), /Retry-After: 1\r/iu)
  let asked = 0 // time goes on by a second in 2000 looks, so that only the bytes are too many
  const slowly = () => new Date(start + ((asked += 1) / 2))
  await check(Math.ceil((LEAST_NAMES_COUNTED * BYTES_PER_NAME) / REPORT_LIMIT_BYTES), slowly, /Retry-After: \d\d\r/iu) // a refused body counts as the largest
})

test('a clock set back does not refuse the next reports', async () => {
  let now = Date.parse('2026-01-01T00:00:00Z')
  const running = await startMonitorServer({ store: makeStubStore(), clock: () => new Date(now) })
  try {
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 429) // at the same moment
    now -= 3600 * 1000
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
  } finally {
    await running.close()
  }
})

test('numbers and times of a report are bounded', () => {
  const report = sampleStrataReport()
  report.host.memory_total_bytes = Number.MAX_SAFE_INTEGER
  report.sent_at = '2026-01-01T00:00:00.123456789Z'
  assert.equal(reportValidationError(report), null)
  report.host.memory_total_bytes = Number.MAX_SAFE_INTEGER + 1
  assert.match(reportValidationError(report), /memory_total_bytes is too large/u)
  report.host.memory_total_bytes = 1
  report.sent_at = `2026-01-01T00:00:00.${'1'.repeat(10)}Z`
  assert.match(reportValidationError(report), /sent_at must be an ISO time/u)
})

test('a disk of more bytes than a number holds is taken as the largest it does', async () => {
  const text = (free, total) => JSON.stringify(sampleStrataReport()).replace('"disk_free_bytes":5000', `"disk_free_bytes":${free}`).replace('"disk_total_bytes":9000', `"disk_total_bytes":${total}`)
  const running = await startMonitorServer({ store: makeStubStore() })
  const send = (body) => rawRequest({ port: running.port, method: 'POST', path: '/report', headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` }, body })
  try {
    assert.equal((await send(text('9223372036853727232', '9223372036854775807'))).status, 204) // 8 EiB, as a shared folder says
    const { host } = running.store.reports[0].data
    assert.deepEqual([host.disk_free_bytes, host.disk_total_bytes], [Number.MAX_SAFE_INTEGER, Number.MAX_SAFE_INTEGER])
    assert.equal(host.memory_total_bytes, 4000)
    assert.equal((await send(text('1e999', '1'))).status, 400)
  } finally {
    await running.close()
  }
})

test('a server that names new routes with each report keeps only the busiest in its history', () => {
  const samples = Array.from({ length: 10 }, (_, second) => ({
    taken_at: new Date(second * 1000),
    data: { requests: { count: 50, errors_4xx: 0, errors_5xx: 0, by_route: Array.from({ length: 50 }, (_route, index) => ({ route: `/${second}/${index}`, count: (second * 50) + index, p50_ms: 1, p95_ms: 1, p99_ms: 1 })) } },
  }))
  const routes = aggregateSamples('strata', samples).requests.by_route
  assert.equal(ROLLUP_ROUTE_LIMIT, 12) // the page draws eight
  assert.equal(routes.length, ROLLUP_ROUTE_LIMIT)
  assert.equal(routes[0].route, '/9/49')
  assert.equal(routes[11].route, '/9/38')
})
