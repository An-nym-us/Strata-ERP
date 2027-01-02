// Runs the C++ tests, each one alone in a process of its own, many at a time.
//
//   node tools/tests.mjs <strata_tests program>               every test
//   node tools/tests.mjs <program> --match "companies|access"  only tests whose name holds one of these words
//   node tools/tests.mjs <program> --part 2/4                  the second of four parts of them: four computers share a run
//   node tools/tests.mjs <program> --progress                  says after every hundred tests how many are done
//   node tools/tests.mjs <program> --accept                    write tests/snapshots as the product is now, and the texts of a new release (tests/released)
//   anything after "--" goes to the test program itself (-- --apps <folder>)
//
// A test alone in its process starts from a clean world: it cannot lean on what an earlier test
// left behind, and cannot hide a fault by leaving something itself. One that crashes or hangs takes
// nothing down with it. Prints what failed and "<n> checks, <m> failed", and fails when anything did.
import { spawn, spawnSync } from 'node:child_process'
import { accessSync, closeSync, constants, existsSync, mkdirSync, openSync, readFileSync, readSync, rmSync, writeFileSync } from 'node:fs'
import { rm } from 'node:fs/promises'
import { cpus, tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

import { untilGiven } from '../client/src/shared/in-turn.js'
import { chosenBy } from './lib.mjs'

const wait = (ms) => new Promise((done) => {
  setTimeout(done, ms)
})

// A test is stopped by the work it did, not by how long it took on a busy computer (427). `limit` is the processor time one
// test may have (milliseconds, all its threads; STRATA_TEST_SECONDS says another, as tools/test.ps1 does for the sanitizers'
// builds, which take about six times a normal one's). One that does
// nothing is not stopped for it: it may rightly wait (for PostgreSQL, a server it started, a lock another run holds). The
// clock has a ceiling all the same, which only a test that hangs reaches: a program that does not say its work
// (STRATA_TEST_WORK) is held to `limit`.
export const limit = (Number(process.env.STRATA_TEST_SECONDS) || 900) * 1000
export const ceilingOf = (most) => Math.max(3 * most, 1_800_000)

// Why a test is to be stopped now, or '' when not: `work` is what it said last of its work (undefined when nothing), `began`
// when it started, `now` the time, `ceiling` the clock's (noticed.mjs gives one from the run with nothing broken).
export function stopWhy(work, began, now, most, ceiling = ceilingOf(most)) {
  if (work >= most) {
    return 'work'
  }
  if (now - began >= ceiling) {
    return 'ceiling'
  }
  return work === undefined && now - began >= most ? 'time' : ''
}

// The most work a retry gets: three normal limits, so a break that hangs cannot stall the check for hours.
export const retryLimit = limit * 3

// How much work the two retries of a test get after a first run that worked `ms` milliseconds: generously more, since
// a break may make it work harder, but never more than `retryLimit` and never measured from a run that was stopped (a
// test that hung says nothing of how much it needs).
export function retryTimeouts(ms, hung = false) {
  const base = hung ? limit : Math.min(ms, limit)
  return {
    retry: Math.min((base * 8) + 15_000, retryLimit),
    afterCrash: Math.min((base * 20) + 60_000, retryLimit),
  }
}

// The path to start a test program by: the whole one, as it runs in its own folder and a path relative to here would be read
// from there. Windows starts no file that is no program. On Linux the C library gives one the system does not know to the
// shell, which runs its lines as commands: only a program (ELF), or a script that says what runs it (#!), is started there. A
// file that is missing is left to the start itself, which says so.
function programToStart(program) {
  const path = resolve(program)
  if (process.platform === 'linux' && existsSync(path)) {
    accessSync(path, constants.X_OK)
    const begin = Buffer.alloc(4)
    const file = openSync(path)
    try {
      readSync(file, begin)
    } finally {
      closeSync(file)
    }
    if (!['\u007fELF', '#!'].some((mark) => begin.toString('latin1').startsWith(mark))) {
      throw new Error(`${path} is no program`)
    }
  }
  return path
}

// The names of the program's tests, in their order: a test's place is the number `--only` takes.
export function listTests(program, args = []) {
  const run = spawnSync(programToStart(program), ['--list', ...args], { cwd: dirname(program), encoding: 'utf8' })
  const lines = (run.stdout || '').split(/\r?\n/u).filter(Boolean)
  if (run.status !== 0 || lines.length === 0) {
    throw new Error(`${program} does not say its tests: ${run.error?.message || run.stderr || `exit ${run.status}`}`)
  }
  return lines
}

// Every run of a test has a name, so that what it left in the database can be told from the others'.
let runs = 0

// The most memory a test, with the programs it starts, may have (megabytes, STRATA_TEST_MEMORY; 629): the test program ends
// itself past it, says "over its memory", and is not run again. No test was seen to need more.
export const memory = Number(process.env.STRATA_TEST_MEMORY) || 8192
// Why a test was stopped: by the runner (`watched`), or by itself over its memory, as the test program says it.
export const stopOf = (watched, out) => watched || (/^ {2}over its memory$/mu.test(out) ? 'memory' : '')
// The most of what a test prints that is kept (letters): its beginning and its end, where its summary is.
const OUT_MOST = 16 * 1024 * 1024
export function keptOut(out) {
  return out.length <= OUT_MOST ? out : `${out.slice(0, OUT_MOST / 4)}\n  ... what it printed past ${OUT_MOST / 1024 / 1024} MB is cut ...\n${out.slice(-OUT_MOST / 2)}`
}

// How many tests go at once: a test waits more than it works (password hashing apart).
export const width = () => Number(process.env.STRATA_TEST_JOBS) || Math.max(2, cpus().length - 2)

// Places for tests on this computer, shared by every run of them at once (a break test beside a full check, two checks of
// two copies): a test takes one before it starts, so all of them together never ask for more processors than there are, and
// none runs past its limit for what the others ask of the computer (325). A place is a file made only where none is; one
// whose run is gone (its process ended without giving it back) is taken over. Two runs that take over the same one at the
// same moment may both start a test: one too many for a while, which is only slower. A run looks at every place of the
// computer, also when it is told to run fewer tests at once (STRATA_TEST_JOBS, inParallel): looking only at the first ones,
// it waited for ever behind another run whose tests hung in just those (670).
const placesFolder = join(tmpdir(), 'strata-test-places')
const isRunning = (pid) => {
  try {
    return !(pid > 0) || (process.kill(pid, 0), true) // a file just made may not say whose it is yet
  } catch {
    return false
  }
}
// Takes the first of `places` that is free, and gives its file; nothing when none is. One whose run is gone is free the next time.
function takeFree(places) {
  for (let at = 0; at < places; at += 1) {
    const place = join(placesFolder, String(at))
    try {
      writeFileSync(place, String(process.pid), { flag: 'wx' })
      return place
    } catch {
      let owner = 0
      try {
        owner = Number(readFileSync(place, 'utf8'))
      } catch {
        // given back this very moment, or not written in yet: nobody's
      }
      if (!isRunning(owner)) {
        rmSync(place, { force: true })
      }
    }
  }
  return ''
}
function takePlace() {
  mkdirSync(placesFolder, { recursive: true })
  const places = Math.max(width(), cpus().length - 2)
  return untilGiven(async () => takeFree(places) || wait(250))
}

// Watches a test's process by the processor time it writes to `said`, and stops it when stopWhy says so. Gives a function
// that ends the watch and says why it was stopped ('work', 'ceiling', 'time' or nothing) and the work last seen
// (milliseconds; -1 when none was said).
function watchWork(child, said, most, ceiling) {
  const began = Date.now()
  let work
  let stopped = ''
  const look = setInterval(() => {
    let text = ''
    try {
      text = readFileSync(said, 'utf8')
    } catch {
      // not written yet
    }
    if (/^\d+$/u.test(text)) {
      work = Number(text)
    }
    stopped ||= stopWhy(work, began, Date.now(), most, ceiling)
    if (stopped) {
      child.kill()
    }
  }, 1000)
  return () => {
    clearInterval(look)
    return { stopped, work: work ?? -1 }
  }
}

// Passes what one stream says on to `keep` in whole lines only. A program's two streams come in pieces that end anywhere: joined as
// they come, a line of the one could begin in the middle of the other's, and "  skip" was then no line of its own any more: a
// test cut short was counted as a whole one. `end` passes on what stood without an end of its line, as a line. A line of more
// than a megabyte is passed on in parts.
const LINE_MOST = 1024 * 1024
export function byLine(keep) {
  let held = ''
  return {
    take(piece) {
      held += piece
      const whole = held.length > LINE_MOST ? held.length : held.lastIndexOf('\n') + 1
      if (whole > 0) {
        keep(held.slice(0, whole))
        held = held.slice(whole)
      }
    },
    end() {
      if (held) {
        keep(`${held}\n`)
        held = ''
      }
    },
  }
}

// Runs `program` with `words` until it ends: what it printed (kept by keptOut), its exit code, and what `watch(child)` gave
// back when it was called at its end. One that could not be started ends with a code of its own, and says why in `out`.
function runToEnd(program, words, env, watch) {
  return new Promise((done) => {
    const child = spawn(programToStart(program), words, { cwd: dirname(program), env })
    const watching = watch(child)
    let out = ''
    const keep = (piece) => (out = keptOut(out + piece))
    const streams = [child.stdout, child.stderr].map((stream) => {
      const lines = byLine(keep)
      stream.setEncoding('utf8') // a letter of several bytes may come in two pieces
      stream.on('data', lines.take)
      return lines
    })
    child.on('error', (failure) => keep(failure.message))
    child.on('close', (code) => {
      streams.forEach((lines) => lines.end())
      done({ out, code, watched: watching() })
    })
  })
}

// Gives back a test's folder and place. A folder that something still holds (an antivirus, a process of the test's still
// ending) is tried for some seconds and then left, and said: it is no failed test.
export async function giveBack(folder, place) {
  await rm(folder, { recursive: true, force: true, maxRetries: 8, retryDelay: 250 }).catch((failure) => {
    console.log(`  the folder ${folder} stays: ${failure.code || failure.message}`)
  })
  await rm(place, { force: true, maxRetries: 8, retryDelay: 250 }).catch((failure) => console.log(`  the place ${place} stays: ${failure.code || failure.message}`))
}

// Whether a sanitizer reported something in what a test printed: of the test program, or of a server it started, whose lines
// it passes on ('[acme] ==12==ERROR: AddressSanitizer: ...'), and whose exit code nobody reads.
export const sanitizerSaid = (out) => /(ERROR|SUMMARY): [A-Za-z]*Sanitizer|runtime error:/u.test(out)

// What a test's run came to, from what it printed, its exit code and why it was stopped ('' when it was not): its checks
// and failures as its summary line says them, and whether it crashed. A program says its summary and then ends: what ends
// after main() (threads, the apps, a sanitizer's report at exit) may still crash it or hang, and its exit code says so. A run
// stopped, ended with another code than its summary's, or with no summary crashed, and failed once at least.
export function outcomeOf(out, code, stopped) {
  const sum = [...out.matchAll(/^(\d+) checks, (\d+) failed\r?$/gmu)].at(-1) // the program's own, a whole line, the last
  const failed = sum ? Number(sum[2]) : 1
  const crashed = !sum || Boolean(stopped) || code !== (failed ? 1 : 0) || sanitizerSaid(out)
  return { checks: sum ? Number(sum[1]) : 0, failed: crashed ? Math.max(failed, 1) : failed, crashed, hung: Boolean(stopped) }
}

// Runs test number `at`; gives { at, checks, failed, crashed, hung, stopped, code, out, ms, work }. One that did not come to its end could not
// drop its tables: that is done for it, or the database swells until every test is slow. It gets a folder of its own for
// what it puts into files. The place and the folder are given back however it ended, also when the program could not start.
export async function runOnce(program, at, args = [], env = process.env, most = limit, ceiling = ceilingOf(most)) {
  const place = await takePlace() // its time runs from when it has one
  const began = Date.now()
  // Short: the names of the databases some tests make begin with it, and their files' paths on Windows have 260 letters at most.
  const name = [began, process.pid, (runs += 1)].map((part) => part.toString(36)).join('x')
  const folder = join(tmpdir(), `strata-test-${name}`)
  try {
    mkdirSync(folder)
    const said = join(folder, 'work')
    const ended = await runToEnd(program, ['--only', String(at), ...args], { ...env, STRATA_TEST_RUN: name, STRATA_TEST_WORK: said, STRATA_TEST_MEMORY: String(memory), TMP: folder, TEMP: folder, TMPDIR: folder }, (child) => watchWork(child, said, most, ceiling))
    const stopped = stopOf(ended.watched.stopped, ended.out)
    const result = { at, ...outcomeOf(ended.out, ended.code, stopped), stopped, code: ended.code, out: ended.out, ms: Date.now() - began, work: ended.watched.work }
    if (result.crashed && env.STRATA_TEST_POSTGRES) {
      // A program broken on purpose (noticed.mjs) cleans with no break switched on, as what it calls (removing a database)
      // may be what is broken; it has a minute all the same, then is stopped.
      const whole = Object.fromEntries(Object.entries(env).filter(([key]) => !key.startsWith('STRATA_BREAK')))
      await runToEnd(program, ['--clean', name], whole, (cleaner) => {
        const stop = setTimeout(() => cleaner.kill(), 60000)
        return () => clearTimeout(stop)
      })
    }
    return result
  } finally {
    await giveBack(folder, place)
  }
}

// A computer without memory left starts no program, or one that ends at once with one of these: that says nothing
// about the test, so it is started again when there may be some. One that printed something had begun, and has answered.
const NO_MEMORY = new Set([0xc0000017, 0xc000012d, 0xc0000142])
export function runTest(...asked) {
  let tries = 0
  return untilGiven(async () => {
    const result = await runOnce(...asked).catch((problem) => ({ problem }))
    if ((!result.problem && !(NO_MEMORY.has(result.code) && !result.out)) || tries >= 40) {
      if (result.problem) {
        throw result.problem
      }
      return result
    }
    tries += 1
    return wait(15_000)
  })
}

// What a test that failed printed about it: the checks, and what its helpers noted beside them (a login that was refused).
export const saidOfFailure = (out) => out.split(/\r?\n/u).filter((line) => /FAIL|^ {2}beside: /u.test(line)).join('\n')

// What stopped a test that did not end by itself, in words.
export function whyStopped(result, most) {
  const seconds = (ms) => `${Math.round(ms / 1000)} seconds`
  const said = {
    work: `it had ${seconds(most)} of processor time and did not end`,
    ceiling: `it did not end in ${seconds(ceilingOf(most))}, with ${seconds(result.work)} of processor time`,
    memory: `it had more than ${memory} MB of memory`,
  }
  return said[result.stopped] || `it did not end in ${seconds(most)} and did not say how much it worked`
}

// Whether a test run failed: a check failed, or it made no checks and did not say it was skipped.
export function testFailed(result) {
  return result.failed > 0 || (result.checks === 0 && !/^ {2}skip /mu.test(result.out))
}

// What a test said it lacks (Skip in tests/Harness.cpp): `wants`, and whether it stopped `short`, with some checks made, or made
// none at all. Nothing when it said no such thing, or failed.
export function skipOf(result) {
  const said = /^ {2}skip ([^:\r\n]+): /mu.exec(result.out)
  return said && !testFailed(result) ? { wants: said[1], short: result.checks > 0 } : null
}

// The tests that did nothing, or stopped half-way, by what they lacked: how many of each, and a line for each lack with every
// name, so that a run without PostgreSQL is not taken for one with it (621). `names` and `results` are in the same order.
export function saidOfSkips(names, results) {
  const told = { skipped: 0, short: 0, lines: [] }
  const lists = new Map()
  results.forEach((result, index) => {
    const skip = skipOf(result)
    if (skip) {
      told[skip.short ? 'short' : 'skipped'] += 1
      const head = `${skip.short ? 'cut short' : 'skipped'} for want of ${skip.wants}`
      lists.set(head, [...(lists.get(head) || []), names[index]])
    }
  })
  told.lines = [...lists].sort(([a], [b]) => (a < b ? 1 : -1)).map(([head, list]) => `  ${head}, ${list.length}: ${list.join(' | ')}`)
  return told
}

// Runs `jobs` (functions giving a promise) with at most `atOnce` at a time; the results in their order.
export async function inParallel(jobs, atOnce) {
  const results = new Array(jobs.length)
  let next = 0
  const doNext = async () => {
    const at = next
    next += 1
    if (at < jobs.length) {
      results[at] = await jobs[at]()
    }
    return at >= jobs.length
  }
  await Promise.all(Array.from({ length: Math.min(atOnce, jobs.length) }, () => untilGiven(doNext)))
  return results
}

// The part of `list` that `part` ('2/4', the second of four) names: every fourth of them from the second on, so that tests which
// stand together, and take equally long, are shared out. All parts together are the whole list, each of it once.
export function partOf(part, list) {
  const [, at, of] = /^([1-9]\d*)\/([1-9]\d*)$/u.exec(part || '') || []
  if (!at || Number(at) > Number(of)) {
    throw new Error(`"${part || ''}" is no part: the second of four is 2/4`)
  }
  return list.filter((_, index) => index % Number(of) === Number(at) - 1)
}

// Once before a run of tests on PostgreSQL, the program clears what runs that are over left there (a crashed test, a check
// that was stopped: 403), writes PostgreSQL's own tables of tables anew when they have grown (325), and says what the server
// lacks for this many tests at once.
export function tidyCatalog(program, env = process.env) {
  if (env.STRATA_TEST_POSTGRES) {
    spawnSync(programToStart(program), ['--tidy', String(width())], { cwd: dirname(program), env, stdio: ['ignore', 'inherit', 'inherit'], timeout: 600_000 })
  }
}

// Under noticed.mjs, the clock's ceiling for a test with a break in it: twenty times what it took with nothing broken
// (`ms`), ten minutes at least.
export const ceilingForBreak = (ms) => Math.max(20 * ms, 600_000)
// Whether a test with a break in it is asked once more: one that died by itself may only have met a computer without
// memory; one that was stopped (its work, the clock, its memory) has answered.
export const asksAgain = (result) => result.crashed && !result.stopped
// Whether a test noticed a break: it failed with it, and once more when it is asked again (`runAgain`), as one that fails now and then by
// itself says nothing of a break. One that was stopped has had all its work, and is not asked twice.
export async function failsWithBreak(first, runAgain) {
  return testFailed(first) && (Boolean(first.stopped) || testFailed(await runAgain()))
}

// What is printed about a test that failed or crashed.
function whatFailed(result, name) {
  if (!result.crashed) {
    return result.failed ? saidOfFailure(result.out) : `  FAIL ${name}: it checks nothing`
  }
  const lines = result.out.split(/\r?\n/u).filter(Boolean)
  // A sanitizer ends with its table of shadow bytes: what it found is said at its top and in its summary.
  const found = lines.filter((line) => /ERROR: \w+Sanitizer|^SUMMARY: \w+Sanitizer|runtime error:/u.test(line))
  const why = result.hung ? whyStopped(result, limit) : `crashed (exit ${result.code})`
  return [`  FAIL ${name}: ${why}`, ...(found.length ? found : lines.slice(-14))].join('\n')
}

// Runs the tests that were asked for, says what came of them, and gives the program's exit code.
async function main() {
  const split = process.argv.indexOf('--')
  const own = split < 0 ? process.argv.slice(2) : process.argv.slice(2, split)
  const passed = split < 0 ? [] : process.argv.slice(split + 1)
  const [program] = own
  const accept = own.includes('--accept')
  const env = { ...process.env, STRATA_ACCEPT: accept ? '1' : '' } // only said here: no setting left behind accepts anything
  if (!program) {
    console.log('usage: node tools/tests.mjs <strata_tests program> [--match <words>] [--part <n>/<of>] [--accept] [--slow] [--progress] [-- <arguments for it>]')
    return 2
  }
  tidyCatalog(program, env)
  const names = listTests(program, passed)
  const matched = own.includes('--match') ? chosenBy(own[own.indexOf('--match') + 1], names) : names
  const wanted = new Set(accept ? names.filter((name) => /^(snapshot|promise|released): /u.test(name)) : matched)
  const all = names.map((name, at) => ({ name, at })).filter((test) => wanted.has(test.name))
  const chosen = own.includes('--part') ? partOf(own[own.indexOf('--part') + 1], all) : all
  let done = 0
  const results = await inParallel(
    chosen.map((test) => async () => {
      const result = await runTest(program, test.at, passed, env)
      if (result.crashed || testFailed(result)) {
        console.log(whatFailed(result, test.name)) // as it happens: a long run is not waited out to mend the first
      }
      done += 1
      if (own.includes('--progress') && done % 100 === 0) {
        console.log(`  ${done} of ${chosen.length} tests are done`)
      }
      return result
    }),
    width(),
  )
  const checks = results.reduce((sum, result) => sum + result.checks, 0)
  const failed = results.reduce((sum, result) => sum + Math.max(result.failed, Number(testFailed(result))), 0)
  if (own.includes('--slow')) {
    // The tests nearest to their limit: by the processor time of all their threads, which the limit counts.
    const slow = results.map((result, index) => ({ ...result, name: chosen[index].name })).sort((a, b) => b.work - a.work)
    slow.slice(0, 12).forEach((test) => console.log(`  ${test.work} ms of processor time in ${test.ms} ms  ${test.name}`))
  }
  if (chosen.some((test, index) => test.name.startsWith('snapshot: ') && results[index].failed)) {
    console.log('  a change that is meant is accepted with: tools\\test.ps1 -Accept')
  }
  const skips = saidOfSkips(chosen.map((test) => test.name), results)
  skips.lines.forEach((line) => console.log(line))
  console.log(`${chosen.length} tests, ${checks} checks, ${failed} failed, ${skips.skipped} skipped, ${skips.short} cut short`)
  // review: which tests may be skipped or cut short and the run still pass, where nobody reads the counts (GitHub, before a commit)
  return failed || !chosen.length ? 1 : 0
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  process.exitCode = await main()
}
