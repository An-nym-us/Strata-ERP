// Tests of how tools/tests.mjs runs a test program: what it gives back however the program ended. Its places are in a folder
// of this test's own, as it takes them from TEMP when it is loaded.
import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { cpus, tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'

const own = mkdtempSync(join(tmpdir(), 'strata-runner-test-'))
Object.assign(process.env, { TEMP: own, TMP: own, TMPDIR: own })
process.env.STRATA_TEST_JOBS = '1'
const { byLine, giveBack, listTests, outcomeOf, partOf, runOnce, saidOfFailure, saidOfSkips, sanitizerSaid, testFailed, tidyCatalog } = await import('../tests.mjs')

// Every test here stands on its own: what several need is made before the first.
const notAProgram = join(own, 'not-a-program.exe')
writeFileSync(notAProgram, 'these are no instructions')
mkdirSync(join(own, 'strata-test-places'))

test('a program that cannot be started gives its place and its folder back', { timeout: 60_000 }, async () => {
  await inTurn(['once', 'and again, in the same place'], () => assert.rejects(runOnce(notAProgram, 0)))
  assert.deepEqual(readdirSync(join(own, 'strata-test-places')), [])
  assert.deepEqual(readdirSync(own).filter((name) => name.startsWith('strata-test-') && name !== 'strata-test-places'), [])
})

test('a file of commands that does not say what runs them is refused, and none of them is run', { timeout: 60_000 }, async () => {
  const commands = join(own, 'commands.exe')
  writeFileSync(commands, "echo run > was-run\necho '1 checks, 0 failed'\n", { mode: 0o755 }) // a shell would run it, and it would pass for a test
  await assert.rejects(runOnce(commands, 0))
  assert.throws(() => listTests(commands))
  try {
    tidyCatalog(commands, { ...process.env, STRATA_TEST_POSTGRES: 'none' })
  } catch {
    // whether this one says it is no program does not matter here, only that nothing of it is run
  }
  assert.equal(existsSync(join(own, 'was-run')), false)
})

test('a script that says what runs it is started, and so is a program', { timeout: 60_000, skip: process.platform === 'win32' && 'Windows starts no scripts' }, async () => {
  const script = join(own, 'script')
  writeFileSync(script, "#!/bin/sh\necho '1 checks, 0 failed'\n", { mode: 0o755 })
  const { checks, failed } = await runOnce(script, 0)
  assert.deepEqual({ checks, failed }, { checks: 1, failed: 0 })
  assert.match((await runOnce(process.execPath, 0)).out, /--only/u) // node says it knows no such option
})

test('a run told to have one test at once takes any free place, not only the first', { timeout: 20_000, skip: cpus().length < 4 && 'this computer has too few places' }, async () => {
  const taken = join(own, 'strata-test-places', '0')
  writeFileSync(taken, String(process.pid)) // another run's test that hangs
  await assert.rejects(runOnce(notAProgram, 0))
  assert.deepEqual(readdirSync(join(own, 'strata-test-places')), ['0'])
  rmSync(taken)
})

test('a folder that something holds stays, and is said; the place is given back all the same', { skip: process.platform !== 'win32' && 'only Windows refuses to remove a folder a process is in' }, async (context) => {
  const folder = join(own, 'held')
  const place = join(own, 'place')
  mkdirSync(folder)
  writeFileSync(place, String(process.pid))
  // It holds the folder once it says something, however long this computer takes to start it, until it is ended below.
  const holder = spawn(process.execPath, ['-e', "console.log('here'); setInterval(() => {}, 60000)"], { cwd: folder, stdio: ['ignore', 'pipe', 'ignore'] })
  await new Promise((here) => {
    holder.stdout.once('data', here)
  })
  const said = context.mock.method(console, 'log', () => {})
  try {
    await giveBack(folder, place)
  } finally {
    spawnSync('taskkill', ['/T', '/F', '/PID', String(holder.pid)], { stdio: 'ignore' })
  }
  assert.ok(existsSync(folder), 'the folder is gone though a process was in it')
  assert.ok(!existsSync(place), 'the place was not given back')
  assert.equal(said.mock.callCount(), 1)
  assert.match(said.mock.calls[0].arguments[0], /^ {2}the folder .*held stays: /u)
})

test('a failed test is shown with its checks and what was noted beside them, and nothing else', () => {
  const out = '  the server says hello\r\n  beside: the login of ann was answered 401: {}\r\n  FAIL t (a.cpp:1): Live\r\nnot beside: this\n3 checks, 1 failed\n'
  assert.equal(saidOfFailure(out), '  beside: the login of ann was answered 401: {}\n  FAIL t (a.cpp:1): Live')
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

test('a test skipped for want of something is counted and named, one that stops half-way apart from it, and neither hides a failure', () => {
  const ran = (out, checks, failed = 0) => ({ out, checks, failed })
  const lacks = (wants) => `  skip ${wants}: a test: of (this): why\r\n  ok   a test\r\n`
  const names = ['one', 'two: of it', 'three', 'four', 'five', 'six']
  const results = [ran(lacks('PostgreSQL'), 0), ran('  ok   x\n', 4), ran(lacks('PostgreSQL'), 3), ran(lacks('PostgreSQL'), 0), ran(lacks('Pebble'), 0), ran(lacks('PostgreSQL'), 3, 1)]
  assert.deepEqual(saidOfSkips(names, results), {
    skipped: 3,
    short: 1,
    lines: ['  skipped for want of PostgreSQL, 2: one | four', '  skipped for want of Pebble, 1: five', '  cut short for want of PostgreSQL, 1: three'],
  })
  assert.deepEqual(saidOfSkips(['x'], [ran('  ok   x\n', 4)]), { skipped: 0, short: 0, lines: [] })
  assert.equal(testFailed(ran(lacks('PostgreSQL'), 0)), false)
  assert.equal(testFailed(ran('  ok   it may skip this\n  a server says: skip it\n', 0)), true) // it checked nothing and did not say why
})

test('what a program says on its two streams is joined by whole lines: a line of the one never begins within the other\'s', () => {
  let out = ''
  const keep = (piece) => {
    out += piece
  }
  const [said, errors] = [byLine(keep), byLine(keep)]
  errors.take('strata database: could not connect: ')
  said.take('  skip PostgreSQL: front ')
  assert.equal(out, '')
  said.take('door\n3 checks, 0 failed')
  errors.take('refused\r\nand one ')
  errors.take('more')
  said.end()
  errors.end()
  said.end()
  assert.equal(out, '  skip PostgreSQL: front door\nstrata database: could not connect: refused\r\n3 checks, 0 failed\nand one more\n')
  assert.equal(saidOfSkips(['front door'], [{ ...outcomeOf(out, 0, ''), out }]).short, 1)
  said.take('x'.repeat((1024 * 1024) + 1)) // without an end: passed on, not held for ever
  assert.ok(out.endsWith('xx'))
})

test('a test has 900 seconds of processor time, or as many as STRATA_TEST_SECONDS says', () => {
  const limitWith = (seconds) => spawnSync(process.execPath, ['--input-type=module', '-e', "const { limit } = await import('./tools/tests.mjs'); console.log(limit)"], {
    cwd: join(import.meta.dirname, '..', '..'),
    encoding: 'utf8',
    env: { ...process.env, STRATA_TEST_SECONDS: seconds },
  }).stdout.trim()
  assert.equal(limitWith(''), '900000')
  assert.equal(limitWith('2700'), '2700000')
})

test('the parts of a run hold every test once between them, shared out one by one; what names no part is refused', () => {
  const list = ['a', 'b', 'c', 'd', 'e', 'f', 'g']
  assert.deepEqual([1, 2, 3].map((part) => partOf(`${part}/3`, list)), [['a', 'd', 'g'], ['b', 'e'], ['c', 'f']])
  assert.deepEqual(partOf('1/1', list), list)
  for (const wrong of [undefined, '', '2', '0/3', '4/3', '1/0', '1/3x', '-1/3', '1.5/3']) {
    assert.throws(() => partOf(wrong, list), /is no part/u)
  }
})
