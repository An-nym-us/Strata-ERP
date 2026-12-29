// The whole program: node hub.mjs with a monitor.conf, against a PostgreSQL of its own where STRATA_PG_ROOT is set; and what
// it says when it cannot start.
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'
import { fileURLToPath } from 'node:url'

import pg from 'pg'

import { hashPassword, newRandomKey } from '../src/keys.mjs'
import { postReport, rawRequest, runNodeScript, sampleStrataReport } from './support/helpers.mjs'
import { NEEDS_POSTGRES, findFreePort, startTemporaryPostgres } from './support/postgres.mjs'

const HUB = fileURLToPath(new URL('../hub.mjs', import.meta.url))
const PASSWORD = 'a long password for ana'

// Runs `work` with a folder that is deleted after it.
async function inFolder(work) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-start-'))
  try {
    return await work(folder)
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 20, retryDelay: 250 })
  }
}

// Starts the program and gives { said, child, over } once it listens.
function startHub(configuration) {
  const child = spawn(process.execPath, [HUB, '-c', configuration], { stdio: ['ignore', 'pipe', 'pipe'] })
  const hub = { said: '', child, over: new Promise((done) => {
    child.once('close', done)
  }) }
  return new Promise((done, failed) => {
    for (const stream of [child.stdout, child.stderr]) {
      stream.on('data', (part) => {
        hub.said += part
        if (hub.said.includes('listening on')) {
          done(hub)
        }
      })
    }
    hub.over.then(() => failed(new Error(`the hub ended: ${hub.said}`)))
  })
}

test('the hub starts from monitor.conf, takes a report, lets a viewer in and keeps what it had over a restart', NEEDS_POSTGRES, () => inFolder(async (folder) => {
  const postgres = await startTemporaryPostgres()
  const hubs = [] // the one that runs, if any
  const start = async () => {
    const hub = await startHub(join(folder, 'monitor.conf'))
    hubs.push(hub)
    return hub.said
  }
  const stop = async () => {
    const hub = hubs.pop()
    hub?.child.kill()
    await hub?.over
  }
  try {
    const admin = new pg.Client({ host: '127.0.0.1', port: postgres.port, user: 'postgres', database: 'postgres' })
    await admin.connect()
    await admin.query('CREATE DATABASE strata_monitor')
    await admin.end()
    const [port, key] = [await findFreePort(), newRandomKey()]
    writeFileSync(join(folder, 'erp.key'), key)
    writeFileSync(join(folder, 'watch.txt'), 'unused')
    writeFileSync(join(folder, 'monitor.conf'), [
      '[options]', `http_port = ${port}`, 'db_host = 127.0.0.1', `db_port = ${postgres.port}`, 'db_user = postgres', 'keep_megabytes = 50',
      '[server:erp]', 'key_file = erp.key', 'databases = acme',
      '[watch:erp-db]', 'host = 127.0.0.1', `port = ${postgres.port}`, 'user = postgres', 'password_file = watch.txt',
      '[viewer:ana]', `password_hash = ${hashPassword(PASSWORD)}`,
    ].join('\n'))
    const overview = async () => {
      const headers = { Host: 'localhost', 'Content-Type': 'application/json' }
      const right = await rawRequest({ port, method: 'POST', path: '/login', headers, body: JSON.stringify({ login: 'ana', password: PASSWORD }) })
      assert.equal(right.status, 204)
      const seen = await rawRequest({ port, path: '/api/overview', headers: { Host: 'localhost', Cookie: right.headers['set-cookie'][0].split(';')[0] } })
      return JSON.parse(seen.body).sources.map((source) => source.name)
    }
    assert.match(await start(), new RegExp(`listening on http://127\\.0\\.0\\.1:${port}/, believing X-Forwarded-For from nobody`, 'u'))
    assert.equal((await postReport(port, { ...sampleStrataReport(), server: 'erp.acme' }, key)).status, 204)
    assert.equal((await postReport(port, { ...sampleStrataReport(), server: 'erp.other' }, key)).status, 403)
    assert.deepEqual(await overview(), ['erp-db', 'erp.acme'])
    await stop()
    await start()
    assert.deepEqual(await overview(), ['erp-db', 'erp.acme'])
  } finally {
    await stop()
    postgres.stop()
  }
}))

test('a certificate or key that cannot be used is said with the settings that name it, before anything else is asked', () => inFolder(async (folder) => {
  for (const file of ['cert.pem', 'key.pem']) {
    writeFileSync(join(folder, file), 'no PEM at all')
  }
  const start = async (lines) => {
    writeFileSync(join(folder, 'monitor.conf'), ['[options]', 'db_host = 127.0.0.1', 'db_port = 1', ...lines].join('\n'))
    return runNodeScript(HUB, ['-c', join(folder, 'monitor.conf')])
  }
  const refused = await start(['tls_certificate = cert.pem', 'tls_key = key.pem'])
  assert.equal(refused.code, 1)
  assert.match(refused.stderr, /^monitor: tls_certificate and tls_key cannot be used: /u)
  assert.match((await start(['tls_certificate = cert.pem', 'tls_key = none.pem'])).stderr, /^monitor: tls_certificate or tls_key cannot be read/u)
  assert.match((await start(['tls_certificate = cert.pem'])).stderr, /^monitor: tls_certificate and tls_key are given together/u)
}))
