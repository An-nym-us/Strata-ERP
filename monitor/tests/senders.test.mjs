// Sender command-line checks: no report key over plain HTTP to another computer, key files use the report-key bounds,
// and fake-strata --once exits nonzero when its report is refused or the hub cannot be reached.
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'
import { fileURLToPath } from 'node:url'

import { readKeyFile, readReportUrl } from '../src/command-line.mjs'
import { LEAST_KEY_LENGTH, MOST_KEY_LENGTH } from '../src/keys.mjs'
import { TEST_KEY, makeStubStore, runNodeScript, startMonitorServer } from './support/helpers.mjs'

const fakeStrataPath = fileURLToPath(new URL('../fake-strata.mjs', import.meta.url))

test('plain HTTP report URLs are refused unless they name this computer', () => {
  for (const url of ['http://localhost:8790/report', 'http://127.0.0.1:8790/report', 'http://[::1]:8790/report', 'HTTP://LOCALHOST:8790/report']) {
    assert.equal(typeof readReportUrl(url), 'string')
  }
  assert.equal(readReportUrl('https://monitor.example.com/report'), 'https://monitor.example.com/report')
  for (const url of ['http://monitor.example.com/report', 'http://localhost.example.com/report', 'http://127.0.0.1.example.com/report', 'http://127.0.0.2:8790/report', 'http://192.168.1.2:8790/report']) {
    assert.throws(() => readReportUrl(url), /https:\/\/ except for this computer/u)
  }
  assert.throws(() => readReportUrl('ftp://127.0.0.1/report'), /http or https/u)
})

test('key files accept the report-key bounds and refuse shorter, longer or spaced keys', () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-key-'))
  try {
    const keyPath = join(folder, 'key.txt')
    for (const [value, accepted] of [
      ['k'.repeat(LEAST_KEY_LENGTH - 1), false],
      ['k'.repeat(LEAST_KEY_LENGTH), true],
      ['k'.repeat(MOST_KEY_LENGTH), true],
      ['k'.repeat(MOST_KEY_LENGTH + 1), false],
      [`${'k'.repeat(LEAST_KEY_LENGTH)} with space`, false],
      [`${'k'.repeat(LEAST_KEY_LENGTH)}\x01`, false],
    ]) {
      writeFileSync(keyPath, value, 'utf8')
      if (accepted) {
        assert.equal(readKeyFile(keyPath), value)
      } else {
        assert.throws(() => readKeyFile(keyPath), /--key-file must hold one key of 32 to 512 letters, digits or signs, no spaces/u)
      }
    }
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})

test('fake-strata --once exits 0 for an accepted report and nonzero when it is refused', async () => {
  const running = await startMonitorServer({ store: makeStubStore(), clock: () => new Date('2026-01-01T00:00:10Z') })
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-fake-'))
  const keyPath = join(folder, 'key.txt')
  writeFileSync(keyPath, TEST_KEY, 'utf8')
  const argumentsList = ['--key-file', keyPath, '--url', `http://127.0.0.1:${running.port}/report`, '--server', 'erp-1', '--once']
  try {
    const accepted = await runNodeScript(fakeStrataPath, argumentsList)
    assert.equal(accepted.code, 0, accepted.stderr)
    const refused = await runNodeScript(fakeStrataPath, argumentsList)
    assert.equal(refused.code, 1)
    assert.match(refused.stderr, /report refused \(429\)/u)
  } finally {
    await running.close()
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})

test('fake-strata --once exits nonzero when the hub cannot be reached', async () => {
  const probe = createServer()
  await new Promise((resolvePromise) => {
    probe.listen(0, '127.0.0.1', resolvePromise)
  })
  const closedPort = probe.address().port
  await new Promise((resolvePromise) => {
    probe.close(resolvePromise)
  })
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-fake-'))
  const keyPath = join(folder, 'key.txt')
  writeFileSync(keyPath, TEST_KEY, 'utf8')
  try {
    const result = await runNodeScript(fakeStrataPath, ['--key-file', keyPath, '--url', `http://127.0.0.1:${closedPort}/report`, '--server', 'erp-1', '--once'])
    assert.equal(result.code, 1)
    assert.match(result.stderr, /fake strata:/u)
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})
