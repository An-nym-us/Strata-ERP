// Tests of how tools/tests.mjs runs a test program: what it gives back however the program ended. Its places are in a folder
// of this test's own, as it takes them from TEMP when it is loaded.
import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { cpus, tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'

const own = mkdtempSync(join(tmpdir(), 'strata-runner-test-'))
process.env.TEMP = process.env.TMP = process.env.TMPDIR = own
process.env.STRATA_TEST_JOBS = '1'
const { giveBack, outcomeOf, runOnce, sanitizerSaid } = await import('../tests.mjs')

// Every test here stands on its own: what several need is made before the first.
const notAProgram = join(own, 'not-a-program.exe')
writeFileSync(notAProgram, 'these are no instructions')
mkdirSync(join(own, 'strata-test-places'))

test('a program that cannot be started gives its place and its folder back', { timeout: 60_000 }, async () => {
  for (let time = 0; time < 2; time += 1) {
    await assert.rejects(runOnce(notAProgram, 0))
  }
  assert.deepEqual(readdirSync(join(own, 'strata-test-places')), [])
  assert.deepEqual(readdirSync(own).filter((name) => name.startsWith('strata-test-') && name !== 'strata-test-places'), [])
})

test('a run told to have one test at once takes any free place, not only the first', { timeout: 20_000, skip: cpus().length < 4 && 'this computer has too few places' }, async () => {
  const taken = join(own, 'strata-test-places', '0')
  writeFileSync(taken, String(process.pid)) // another run's test that hangs
  await assert.rejects(runOnce(notAProgram, 0))
  assert.deepEqual(readdirSync(join(own, 'strata-test-places')), ['0'])
  rmSync(taken)
})

test('a folder that something holds stays, and is said; the place is given back all the same', { skip: process.platform !== 'win32' && 'only Windows refuses to remove a folder a process is in' }, async () => {
  const folder = join(own, 'held')
  const place = join(own, 'place')
  mkdirSync(folder)
  writeFileSync(place, String(process.pid))
  const holder = spawn('cmd', ['/c', 'ping -n 60 127.0.0.1 >nul'], { cwd: folder, stdio: 'ignore' })
  await new Promise((started) => holder.on('spawn', started))
  await new Promise((wait) => setTimeout(wait, 1000))
  const said = []
  const log = console.log
  console.log = (line) => said.push(line)
  try {
    await giveBack(folder, place)
  } finally {
    console.log = log
    spawnSync('taskkill', ['/T', '/F', '/PID', String(holder.pid)], { stdio: 'ignore' })
  }
  assert.ok(existsSync(folder) && !existsSync(place))
  assert.equal(said.length, 1)
  assert.match(said[0], /^ {2}the folder .*held stays: /)
})

test('a sanitizer report fails a run, also from a server the test started, and only the summary of the program counts', () => {
  assert.equal(sanitizerSaid('[acme] ==12==ERROR: AddressSanitizer: heap-use-after-free on address'), true)
  assert.equal(sanitizerSaid('SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior a.cpp:3:7'), true)
  assert.equal(sanitizerSaid('a.cpp:3:7: runtime error: signed integer overflow'), true)
  assert.equal(sanitizerSaid('  ok   a test of errors\n5 checks, 0 failed\n'), false)
  assert.deepEqual(outcomeOf('[acme] ==12==ERROR: AddressSanitizer: x\n5 checks, 0 failed\n', 0, ''), { checks: 5, failed: 1, crashed: true, hung: false })
  // A summary printed inside a line (a check's condition) is not the program's, and the last whole line is.
  const fail = '  FAIL t (a.cpp:1): Lines.back() == "1 checks, 0 failed"\n3 checks, 0 failed\n4 checks, 1 failed\r\n'
  assert.deepEqual(outcomeOf(fail, 1, ''), { checks: 4, failed: 1, crashed: false, hung: false })
  assert.deepEqual(outcomeOf('  FAIL t: "1 checks, 0 failed"\n', 0, ''), { checks: 0, failed: 1, crashed: true, hung: false })
})
