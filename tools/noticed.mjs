// Does a test notice when a changed line is broken? Run by `check.mjs --all` before every commit.
//
//   node tools/noticed.mjs                   the lines changed since the last commit
//   node tools/noticed.mjs --since <commit>  the lines changed since then
//   node tools/noticed.mjs --whole           every line (hours); --files <words> only files whose path holds one of "one|two"
//   --tests                                  with --whole: also the tests that notice no break at all
//   --open                                   only what no test noticed the last time, and what is new: while
//                                            working through them (the check itself asks about every one)
//   --list                                   only says what would be tried (with --open: what no test noticed so far), and builds nothing
//   --keep <file>                            also writes what was found there, as JSON
//   STRATA_BUILD_JOBS and STRATA_TEST_JOBS   how many files are built, and tests run, at a time: as many as there is room for
//
// Every way to break those lines (tools/breaks.mjs) is built in at once, in a copy of the project
// beside the build folder, each switched on by a number while a test runs. A first run of every test
// records which breaks it passes by; each break then only needs those tests. The few most likely to
// notice it are asked first; what is left is asked of every test that passes by, many breaks at once:
// a test that still passes notices none of them, one that fails is asked again with half of them, and
// so on down to the one. A break no test notices fails the check, and there are two ways past it: a
// test that does notice, or, where breaking the line changes nothing a test could see, the reason in
// a comment on the line or the one above, for every break of the line or only for those named:
//   // untested: <why>
//   // untested (always so): <why>
import { execFileSync, spawnSync } from 'node:child_process'
import { appendFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'

import { firstInTurn, inTurn } from '../client/src/shared/in-turn.js'
import { breaksOf, isWatched, linuxLines, testsAt, withBreaks, withoutBreak } from './breaks.mjs'
import { chosenBy, powerShellLiteral, projectFiles, read, renamedBaseline, root } from './lib.mjs'
import { asksAgain, ceilingForBreak, failsWithBreak, inParallel, listTests, retryTimeouts, runTest, testFailed, tidyCatalog, width } from './tests.mjs'

const option = (name) => (process.argv.includes(name) ? process.argv[process.argv.indexOf(name) + 1] : undefined)
const whole = process.argv.includes('--whole')
const since = whole ? 'HEAD' : renamedBaseline(option('--since') || 'HEAD') // a line where only a name changed is not a changed line
const build = process.env.STRATA_BUILD_DIR || join(root, 'build')
const copy = `${build}-noticed-source`
const out = `${build}-noticed`
const notes = join(out, 'reached')
const last = join(out, 'last.json') // which test noticed each break the last time, as [key, test]

const progress = join(out, 'progress.txt') // what is said, as it is said: the check shows it only at the end
mkdirSync(out, { recursive: true })
const say = (text) => {
  console.log(text)
  appendFileSync(progress, `${new Date().toLocaleTimeString()} ${text}\n`)
}
const stop = (text) => {
  say(`error: ${text}`)
  process.exit(2)
}

// The lines that only moved since `since`, by file: git finds the blocks that left one place and came to
// another, word for word but for their indentation (a file split by subject is nothing but such blocks).
// A moved line is not a changed line: what was asked of it where it stood has been asked.
let movedSince = null
function movedLines(commit) {
  if (movedSince && movedSince.since === commit) {
    return movedSince.byFile
  }
  const mark = '\x1b[1;35m+' // how the options below colour a line that moved here
  const said = execFileSync('git', ['-c', 'color.diff.newMoved=bold magenta', 'diff', '--color=always', '--color-moved=blocks', '--color-moved-ws=allow-indentation-change', '-U0', commit], {
    cwd: root,
    encoding: 'utf8',
    maxBuffer: 1 << 28,
  })
  const byFile = new Map()
  let file = null
  let at = 0
  for (const raw of said.split('\n')) {
    const line = raw.replace(/\p{Cc}\[[0-9;]*m/gu, '')
    const named = /^\+\+\+ b\/(.*)$/u.exec(line)
    const hunk = /^@@ -\S+ \+(\d+)(?:,\d+)? @@/u.exec(line)
    if (named) {
      file = named[1].trim()
    } else if (hunk) {
      at = Number(hunk[1])
    } else if (file && line.startsWith('+')) {
      if (raw.startsWith(mark)) {
        byFile.set(file, (byFile.get(file) || new Set()).add(at))
      }
      at += 1
    }
  }
  movedSince = { since: commit, byFile }
  return byFile
}

// The lines of `file` that are new or changed since `since`: a Set, or null for all of them.
function changedLines(file, commit) {
  const moved = movedLines(commit).get(file) || new Set()
  const known = spawnSync('git', ['cat-file', '-e', `${commit}:${file}`], { cwd: root })
  if (known.status !== 0) {
    if (!moved.size) {
      return null // a new file
    }
    return new Set(read(file).split('\n').map((_, index) => index + 1).filter((line) => !moved.has(line))) // a new file that others' lines moved into
  }
  const lines = new Set()
  for (const found of execFileSync('git', ['diff', '-U0', '-w', commit, '--', file], { cwd: root, encoding: 'utf8' }).matchAll(/^@@ -\S+ \+(\d+)(?:,(\d+))? @@/gmu)) {
    for (let at = 0; at < Number(found[2] ?? 1); at += 1) {
      if (!moved.has(Number(found[1]) + at)) {
        lines.add(Number(found[1]) + at)
      }
    }
  }
  return lines
}

// The tests whose own lines are new or changed since `since`, by name: they were written for what changed,
// and so each of them that passes by a break is asked about it, before the others and beyond their number.
function touchedTests(commit) {
  const names = new Set()
  for (const file of projectFiles().filter((one) => /^tests\/.+\.cpp$/u.test(one))) {
    testsAt(read(file), changedLines(file, commit)).forEach((name) => names.add(name))
  }
  return names
}

// The breaks to try, and how many were set aside by a written reason or can only be tried on Linux.
function chosenBreaks() {
  const breaks = []
  let excused = 0
  let onLinux = 0
  let bare = 0
  const watched = projectFiles().filter(isWatched)
  for (const file of process.argv.includes('--files') ? chosenBy(option('--files'), watched) : watched) {
    const lines = whole ? null : changedLines(file, since)
    if (lines && !lines.size) {
      continue
    }
    const text = read(file)
    const said = text.split('\n')
    const reasonIn = (found, what) => found && (!found[1] || found[1].split('; ').some((kind) => what.startsWith(kind)))
    const reason = ({ line, what }) => reasonIn(/\/\/ untested(?: \((.+?)\))?: \S/u.exec(said[line - 1] || ''), what) || reasonIn(/^\s*\/\/ untested(?: \((.+?)\))?: \S/u.exec(said[line - 2] || ''), what)
    const elsewhere = linuxLines(text)
    const known = breaksOf(text)
    bare += withoutBreak(text, known, lines).length
    for (const one of known) {
      if (lines && !lines.has(one.line)) {
        continue
      }
      if (elsewhere.has(one.line)) {
        onLinux += 1
      } else if (reason(one)) {
        excused += 1
      } else {
        breaks.push({ ...one, file, id: breaks.length })
      }
    }
  }
  return { breaks, excused, onLinux, bare }
}

// What every file of the copy starts with: which break is on, and, in the first run, which were passed by.
const header = `// Put in front of every file by tools/noticed.mjs.
#pragma once
#if _MSVC_LANG >= 202002L // CMake also tries the compiler out on files of its own, with an older standard
#include <cstdio>
#include <cstdlib>
#include <process.h>
#include <string>
#include <type_traits>
#include <vector>
struct FStrataBreaks
{
	std::vector<char> On;
	std::vector<char> Passed;
	FILE* Notes = nullptr; // written as each break is first passed: a program that crashes on purpose (a child of a test) says too
	static std::string Setting(const char* Name)
	{
		char* Value = nullptr;
		size_t Size = 0;
		std::string Out;
		if (_dupenv_s(&Value, &Size, Name) == 0 && Value)
		{
			Out = Value;
		}
		std::free(Value);
		return Out;
	}
	FStrataBreaks()
	{
		On.resize(100000);
		const std::string Numbers = Setting("STRATA_BREAK"); // "12" or "12,40,41"
		for (size_t At = 0; At < Numbers.size(); At = Numbers.find(',', At) == std::string::npos ? Numbers.size() : Numbers.find(',', At) + 1)
		{
			On[std::atoi(Numbers.c_str() + At)] = 1;
		}
		const std::string Folder = Setting("STRATA_BREAKS_PASSED");
		if (!Folder.empty() && fopen_s(&Notes, (Folder + "." + std::to_string(_getpid()) + "." + std::to_string(reinterpret_cast<size_t>(this))).c_str(), "w") == 0 && Notes)
		{
			Passed.resize(100000);
		}
	}
	~FStrataBreaks()
	{
		if (Notes)
		{
			std::fclose(Notes);
		}
	}
	void Note(int Id)
	{
		if (!Passed[Id])
		{
			Passed[Id] = 1;
			std::fprintf(Notes, "%d\\n", Id);
			std::fflush(Notes);
		}
	}
};
inline FStrataBreaks GStrataBreaks;
inline bool StrataBreakNow(int Id)
{
	if (!GStrataBreaks.Passed.empty())
	{
		GStrataBreaks.Note(Id);
	}
	return GStrataBreaks.On[Id] != 0;
}
constexpr bool StrataBreak(int Id)
{
	return std::is_constant_evaluated() ? false : StrataBreakNow(Id);
}
#endif
`

const writeIfNew = (path, text) => {
  if (!existsSync(path) || readFileSync(path, 'utf8') !== text) {
    mkdirSync(dirname(path), { recursive: true })
    writeFileSync(path, text)
  }
}

// Brings the copy up to date with these breaks built in. Only files that differ are written, so
// that a second build has little to do.
function writeCopy(breaks) {
  const listed = execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard', '-z'], { cwd: root, encoding: 'utf8' }).split('\0')
  const wanted = new Set()
  for (const file of listed.filter((one) => one && !/^client\//u.test(one) && existsSync(join(root, one)))) {
    wanted.add(file)
    const mine = breaks.filter((one) => one.file === file)
    const path = join(copy, file)
    if (mine.length) {
      writeIfNew(path, withBreaks(read(file), mine))
      continue
    }
    const bytes = readFileSync(join(root, file))
    if (!existsSync(path) || !readFileSync(path).equals(bytes)) {
      mkdirSync(dirname(path), { recursive: true })
      writeFileSync(path, bytes)
    }
  }
  for (const entry of readdirSync(copy, { recursive: true, withFileTypes: true })) {
    const path = join(entry.parentPath, entry.name)
    const file = path.slice(copy.length + 1).replaceAll('\\', '/')
    if (entry.isFile() && !wanted.has(file) && file !== 'StrataBreaks.h') {
      rmSync(path)
    }
  }
  writeIfNew(join(copy, 'StrataBreaks.h'), header)
}

// Builds the copy; the compiler's errors as [{ file, line }], or [] when it is built.
// With /O2, as the product is built: cl 19.51 writes a loop's old index back when it shrinks this copy with /O1.
// Its warnings are shown and do not stop it, here alone, by the owner's word of 2026-12-24 ("Show, don't stop"): a line broken on
// purpose often earns one, and the compiler would refuse it before any test was asked. Nothing built here is ever kept or given
// to anybody: the copies are thrown away, and the code they are made from is built with every warning stopping it.
function buildCopy() {
  const studio = powerShellLiteral(join(root, 'tools', 'studio.ps1'))
  const builder = powerShellLiteral(join(root, 'tools', 'build.bat'))
  const pg = process.env.STRATA_PG_ROOT ? ` "-DPostgreSQL_ROOT=${process.env.STRATA_PG_ROOT.replaceAll('\\', '/')}"` : ''
  const cmake = powerShellLiteral(`-DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=/O2 /DNDEBUG" -DSTRATA_WARNINGS_AS_ERRORS=OFF -DCMAKE_CXX_COMPILER=cl${pg}`)
  const script = `. '${studio}'; $env:STRATA_CMAKE_ARGS = '${cmake}'; & '${builder}' (Join-Path $latest 'VC\\Auxiliary\\Build\\vcvars64.bat') '${powerShellLiteral(copy)}' '${powerShellLiteral(out)}'; exit $LASTEXITCODE`
  const run = spawnSync('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script], {
    encoding: 'utf8',
    maxBuffer: 1 << 28,
    env: { ...process.env, CL: `/FI"${join(copy, 'StrataBreaks.h')}"`, STRATA_BUILD_ARGS: `-k 0${Number(process.env.STRATA_BUILD_JOBS) ? ` -j ${Number(process.env.STRATA_BUILD_JOBS)}` : ''}` },
  })
  if (run.status === 0) {
    return []
  }
  const errors = []
  const said = `${run.stdout}\n${run.stderr}`
  for (const found of said.matchAll(/^(.+?)\((\d+)(?:,\d+)?\): (?:fatal )?(?:error|note)\b.*$/gmu)) {
    const path = found[1].trim().replaceAll('\\', '/').toLowerCase()
    const folder = `${copy.replaceAll('\\', '/').toLowerCase()}/`
    const file = path.startsWith(folder) ? path.slice(folder.length) : path.replace(/^(\.\.\/)+[^/]*source\//u, '')
    errors.push({ file, line: Number(found[2]), text: found[0] })
  }
  if (!errors.some((one) => /error/u.test(one.text))) {
    stop(`the copy does not build:\n${said.split('\n').filter((line) => /error|FAILED|CMake/iu.test(line)).slice(0, 12).join('\n')}`)
  }
  return errors
}

// Builds, leaving out the breaks that do not compile; what is left can be switched on.
function buildWith(breaks) {
  let left = breaks
  for (let round = 0; round < 12; round += 1) {
    writeCopy(left)
    const errors = buildCopy()
    if (!errors.length) {
      return left
    }
    const starts = new Map()
    const wrong = new Set()
    for (const one of left) {
      const text = starts.get(one.file) || read(one.file)
      starts.set(one.file, text)
      one.lines ??= [text.slice(0, one.at).split('\n').length, text.slice(0, one.to).split('\n').length]
    }
    for (const error of errors) {
      // The smallest piece around the line; the breaks of one piece stand or fall together.
      const around = left.filter((one) => one.file.toLowerCase() === error.file && one.lines[0] <= error.line && error.line <= one.lines[1])
      const least = Math.min(...around.map((one) => one.lines[1] - one.lines[0]))
      around.filter((one) => one.lines[1] - one.lines[0] === least).forEach((one) => wrong.add(one.id))
    }
    if (!wrong.size) {
      stop(`the copy does not build, and no break is to blame:\n${errors.slice(0, 8).map((one) => one.text).join('\n')}`)
    }
    say(`  ${wrong.size} of ${left.length} breaks do not compile and are left out:`)
    left.filter((one) => wrong.has(one.id)).forEach((one) => say(`    ${one.file}:${one.line} ${one.what}: ${one.text.trim().slice(0, 170)}`))
    left = left.filter((one) => !wrong.has(one.id))
  }
  return stop('the copy does not build after 12 tries')
}

const began = Date.now()
const minutes = () => `${((Date.now() - began) / 60000).toFixed(1)} min`
const { breaks: chosen, excused, onLinux, bare } = chosenBreaks()
const keyOf = (one) => [one.file, one.what, one.text].join('|')
const before = new Map(existsSync(last) ? JSON.parse(readFileSync(last, 'utf8')) : [])
const all = process.argv.includes('--open') ? chosen.filter((one) => !before.has(keyOf(one))) : chosen
const excuse = (excused ? `, ${excused} set aside by a written reason` : '') + (onLinux ? `, ${onLinux} in code that is only built on Linux, not tried` : '') + (bare ? `; ${bare} lines have nothing this program knows to break (declarations, texts, calls): no test was asked for them` : '')
if (process.argv.includes('--list')) {
  all.forEach((one) => console.log(`${one.file}:${one.line} ${one.what}: ${one.text.trim().slice(0, 170)}`))
  process.exit(0)
}
if (!all.length) {
  say(`nothing was broken: no line that can be changed since ${since === 'HEAD' ? 'the last commit; --since <commit> asks about those before it' : since}${excuse}`)
  process.exit(0)
}
say(`${all.length} ways to break ${new Set(all.map((one) => `${one.file}:${one.line}`)).size} lines${excuse}`)
mkdirSync(copy, { recursive: true })
const breaks = buildWith(all)
say(`built after ${minutes()}`)

// Every test once on each storage, noting the breaks it passes by.
const program = join(out, 'strata_tests.exe')
const paths = process.env.STRATA_PG_ROOT ? `${join(process.env.STRATA_PG_ROOT, 'bin')};${process.env.PATH}` : process.env.PATH
const stores = [{ name: 'in memory', env: { STRATA_TEST_POSTGRES: '' } }]
if (process.env.STRATA_PG_ROOT && process.env.STRATA_TEST_POSTGRES) {
  stores.push({ name: 'on PostgreSQL', env: { STRATA_TEST_POSTGRES: process.env.STRATA_TEST_POSTGRES } })
}
const base = { ...process.env, PATH: paths, STRATA_ACCEPT: '', STRATA_BREAK: '' }
process.env.PATH = paths
tidyCatalog(program, base)
const names = listTests(program)
rmSync(notes, { recursive: true, force: true })
mkdirSync(notes, { recursive: true })
const tries = await inParallel(
  stores.flatMap((store, place) => names.map((name, at) => ({ store, place, name, at, breaks: new Set() }))).map((one) => async () => {
    const result = await runTest(program, one.at, [], { ...base, ...one.store.env, STRATA_BREAKS_PASSED: join(notes, `${one.place}-${one.at}`) })
    return { ...one, ms: result.ms, work: result.work >= 0 ? result.work : result.ms, ok: !testFailed(result), result }
  }),
  width(),
)
for (const file of readdirSync(notes)) {
  const [place, at] = file.split('.')[0].split('-').map(Number)
  const one = tries[(place * names.length) + at]
  readFileSync(join(notes, file), 'utf8').split('\n').filter(Boolean).forEach((id) => one.breaks.add(Number(id)))
}
const broken = tries.filter((one) => !one.ok)
if (broken.length) {
  // What each said is kept: a test that fails once in many runs is never seen again to be asked.
  for (const { name, store, result } of broken.slice(0, 5)) {
    console.log(`${name} (${store.name}): exit code ${result.code}${result.hung ? ', it hung' : ''}\n${result.out.trim().split('\n').slice(-25).join('\n')}`)
  }
  stop(`${broken.length} tests fail with nothing broken: ${broken.slice(0, 5).map((one) => `${one.name} (${one.store.name})`).join('; ')}`)
}

// Each break: the tests that pass by it until one fails. First the one that noticed it the last time,
// then those that noticed a break near it, then those that pass by the most of that file's code which few
// others pass by (the tests written for it), in memory before PostgreSQL.
// What is known is written down as it is found, so that a run that is stopped was not for nothing.
const keepNotes = () => writeFileSync(last, JSON.stringify([...before]))
// How many tests are asked about one break by itself. Those written with the change come first, but not all of them:
// after a big change that is most tests there are, and what is left is asked of every test anyway, many breaks at once.
const MOST = { written: 8, memory: 5, postgres: 2 }
const touched = whole ? new Set() : touchedTests(since)
const byFile = Map.groupBy(breaks, (one) => one.file)
// How much a test is about a stretch of code: what few other tests pass by counts for more than what all of them do.
const passers = new Map(breaks.map((one) => [one.id, tries.filter((test) => test.breaks.has(one.id)).length]))
const worth = (around, test) => around.reduce((sum, each) => sum + (test.breaks.has(each.id) ? 1 / passers.get(each.id) : 0), 0)
const noticers = new Map() // by file: [{ line, name }]
const likely = (one, test) => {
  if (before.get(keyOf(one)) === test.name) {
    return -1
  }
  const near = (noticers.get(one.file) || []).filter((each) => each.name === test.name).map((each) => Math.abs(each.line - one.line))
  return Math.min(100, ...near) // farther away it says nothing
}
// Every five minutes it says where it stands and how many times a test was run: a hundred breaks that nothing notices can
// take an hour, and a run that does far too much work has to show.
let asks = 0
let stand = () => ''
const everyFive = setInterval(() => say(`  ${stand()}, ${asks} test runs, ${minutes()}`), 300_000)
everyFive.unref()
// One that died by itself may only have met a computer without memory: it is asked once more, with work to spare, and so is one
// that failed with a single break, as it must fail each time. One that was stopped (its work, the clock, its memory) has answered.
// How much work is bounded by retryTimeouts, and the clock by ceilingForBreak: a break that only waits (a lock never let go of)
// holds a place for that long, not for the runner's half hour.
const failsWith = async (test, some) => {
  asks += 1
  const env = { ...base, ...test.store.env, STRATA_BREAK: some.map((one) => one.id).join(',') }
  const waits = retryTimeouts(test.work, test.result.hung)
  const ceiling = ceilingForBreak(test.ms)
  const first = await runTest(program, test.at, [], env, waits.retry, ceiling)
  const again = () => runTest(program, test.at, [], env, waits.afterCrash, ceiling)
  if (some.length > 1) {
    return testFailed(asksAgain(first) ? await again() : first) // which of them it is comes out one by one
  }
  const noticed = await failsWithBreak(first, again)
  if (!noticed && testFailed(first)) {
    say(`  "${test.name}" failed once with a break and then not again: it does not count`)
  }
  return noticed
}
const noticedBy = (one, test) => {
  one.noticed.push(test.name)
  before.set(keyOf(one), test.name)
  noticers.set(one.file, [...(noticers.get(one.file) || []), { line: one.line, name: test.name }])
}
let done = 0
stand = () => `${done} of ${breaks.length} tried`
await inParallel(
  breaks.map((one) => async () => {
    const able = tries.filter((test) => test.breaks.has(one.id))
    const around = byFile.get(one.file)
    // Over the whole code PostgreSQL is asked only about what memory never reaches: it would double the hours.
    const ranked = (whole && able.some((test) => !test.place) ? able.filter((test) => !test.place) : able).map((test) => ({ test, near: likely(one, test), worth: worth(around, test) })).sort((a, b) => a.near - b.near || a.test.place - b.test.place || b.worth - a.worth).map(({ test }) => test)
    const written = ranked.filter((test) => touched.has(test.name))
    const others = ranked.filter((test) => !touched.has(test.name))
    const reached = [...written.slice(0, MOST.written), ...others.filter((test) => !test.place).slice(0, MOST.memory), ...others.filter((test) => test.place).slice(0, MOST.postgres)]
    one.reached = new Set(ranked.map((test) => test.name)).size
    one.noticed = []
    const noticer = await firstInTurn(reached, async (test) => (await failsWith(test, [one])) && test)
    if (noticer) {
      noticedBy(one, noticer)
    }
    done += 1
    if (done % 100 === 0) {
      say(`  ${done} of ${breaks.length} tried, ${minutes()}`)
      keepNotes()
    }
  }),
  width(),
)

// What none of those noticed is asked of every test that passes by it, in halves (see above).
const open = (some) => some.filter((one) => !one.noticed.length)
say(`  ${open(breaks).length} of ${breaks.length} go on to every test that passes by them, ${minutes()}`)
const ask = async (test, some) => {
  const left = open(some) // another test may have noticed some meanwhile
  if (!left.length || !(await failsWith(test, left))) {
    return
  }
  if (left.length === 1) {
    noticedBy(left[0], test)
    return
  }
  const half = Math.ceil(left.length / 2)
  await ask(test, left.slice(0, half))
  await ask(test, left.slice(half))
}
// Of one line's breaks only the first that is switched on does anything, so no two of them are asked together.
const layersOf = (some) => {
  const layers = []
  const seen = new Map()
  for (const one of some) {
    const place = `${one.file}:${one.line}`
    const nth = seen.get(place) || 0
    seen.set(place, nth + 1)
    layers[nth] = [...(layers[nth] || []), one]
  }
  return layers
}
// What goes on from here was noticed by nobody in this run, whatever an earlier one wrote down.
open(breaks).forEach((one) => before.delete(keyOf(one)))
keepNotes()
// The sweeps over every model take minutes on PostgreSQL, and looking for the one break in halves runs them again and again:
// they are asked in memory only. At worst a break is said to be unnoticed that one of them would have noticed.
const LONGEST = 60_000
const sweeps = tries.filter((test) => test.place && test.ms > LONGEST)
say(`  ${sweeps.length} tests of more than a minute on PostgreSQL are left out of that`)
let asked = 0
stand = () => `${asked} of ${tries.length} tests asked`
await inParallel(
  // The quick ones first, so that little is left for the slow.
  tries.filter((test) => (!whole || !test.place) && !sweeps.includes(test)).sort((a, b) => a.ms - b.ms).map((test) => async () => {
    await inTurn(layersOf(breaks.filter((one) => test.breaks.has(one.id))), (layer) => ask(test, layer))
    asked += 1
    if (asked % 50 === 0) {
      say(`  ${asked} of ${tries.length} tests asked, ${open(breaks).length} breaks left, ${minutes()}`)
      keepNotes()
    }
  }),
  width(),
)
// Asked together, one break can still hide another (a step left out that leads to it): what is left is asked by
// itself of the 25 quickest tests that pass by.
const rest = open(breaks)
stand = () => `${open(rest).length} of ${rest.length} still open`
say(`  ${rest.length} are asked one by one, ${minutes()}`)
await inParallel(
  rest.flatMap((one) => tries.filter((test) => test.breaks.has(one.id) && (!whole || !test.place)).sort((a, b) => a.ms - b.ms).slice(0, 25).map((test) => async () => {
    if (!one.noticed.length && (await failsWith(test, [one]))) {
      noticedBy(one, test)
    }
  })),
  width(),
)
for (const one of open(breaks)) {
  before.delete(keyOf(one))
  say(`  NOT NOTICED ${one.file}:${one.line} ${one.what}: ${one.text.slice(0, 120)} (${one.reached ? `${one.reached} tests pass by it` : 'no test comes here'})`)
}

// A test that was never the first to notice: does it notice anything it passes by?
const idle = []
if (process.argv.includes('--tests')) {
  const useful = new Set(breaks.flatMap((one) => one.noticed))
  await inParallel(
    names.filter((name) => !useful.has(name)).map((name) => async () => {
      const own = tries.filter((test) => test.name === name)
      const passed = breaks.filter((one) => own.some((test) => test.breaks.has(one.id)))
      const most = Math.min(300, passed.length)
      const some = Array.from({ length: most }, (_, at) => passed[Math.floor((at * passed.length) / most)]) // spread over all it passes by
      if (!(await firstInTurn(some, (one) => failsWith(own.find((test) => test.breaks.has(one.id)), [one])))) {
        idle.push(name)
      }
    }),
    width(),
  )
  idle.forEach((name) => say(`  NOTICES NOTHING ${name}`))
}

keepNotes()
const missed = breaks.filter((one) => !one.noticed.length)
if (option('--keep')) {
  writeFileSync(option('--keep'), JSON.stringify({ tests: names, idle, breaks: breaks.map(({ file, line, what, text, kind, reached, noticed }) => ({ file, line, what, text, kind, reached, noticed })) }, null, 1))
}
say(`noticed: ${breaks.length} breaks tried, ${missed.length} not noticed${excuse}, ${minutes()}`)
process.exitCode = missed.length ? 1 : 0
