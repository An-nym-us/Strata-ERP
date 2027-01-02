// The project checks itself. One command, before every commit:
//
//   node tools/check.mjs          the quick checks (a few seconds)
//   node tools/check.mjs --all    also builds the C++ and runs every test
//   node tools/check.mjs --all --cross   and the sample apps built by the other compilers found
//
// Quick checks:
//   index      INDEX.md, INDEX-symbols.md, INDEX-tests.md and REFERENCE.md match the code
//   private    no file names the computer or the person it was written on
//   docs       the README and the roadmap agree with the code, their links lead somewhere,
//              and the sections that must never be lost are there
//   comments   every source file opens by saying what it is for (that sentence is its index entry)
//   apps       every app's manifest names files that exist, every model class is registered, and no method name is
//              declared with two signatures, which would keep the app from being mounted
//   access     the host reads storage only where a comment says which access check covers it;
//              lists the models no access row names (administrators only)
//   repeats    no block of code is written twice
//   rights     says which lines of tests/snapshots (who may do what, what is stored) changed since the last commit
//   format     the C++ is formatted as .clang-format says
//   length     no function of the host, the SDK, the apps or the benchmarks is longer than 60 lines, but
//              those listed in tools/lists/long-functions.txt, which were when the rule came: none is added to
//              that list and none on it grows (`--shorter` takes off what was split since)
//   memory     no C++ of the host, the SDK or the apps holds memory by hand (new, delete, malloc, free) but in the
//              files tools/lists/own-memory.txt names, each with its reason; and none goes over a view of a list that is gone
//   bytes      no whole structure is sent, saved or compared as bytes: a structure's unused bytes hold whatever was there before.
//              A place that is right says why (`// bytes: <why>`); TextOver() takes only what has none (SdkMemory.h)
//   warnings   no warning of a compiler or an analyzer is switched off, turned down or shown without stopping the build, in our
//              own code or for others': what it says is mended. The names the owner agreed to in writing, each in its
//              place, stand in cmake/warnings-shown.txt alone, and nothing else is let through
//   endings    nothing in the host ends the program but main(): what it works with ends with an object there (Host::FProgramRun)
//   single     no two files of one program define a type of one name, as the linker would take one for both without a word
//   listed     every file of tests is one the build lists, or its tests would never run and nobody would know
//   eslint     ESLint finds nothing in the JavaScript and Vue files, every rule it holds and every one of its Vue plugin
//              being on (client/eslint.config.js), and no comment asks it to look away (tools/eslint.mjs). The 78 rules of
//              tools/lists/eslint-shown.txt are shown, for this release only, by the owner's yes of 2026-12-24
//   sql        only the connection sends SQL, and only as FSql, which can hold nothing from outside: written text,
//              names and texts quoted by libpq, numbers and parameter places (src/storage/PostgresSql.h)
//   readers    every place the host, the SDK or the apps read JSON or XML says on the line above which fuzz target
//              reaches it (`// fuzzed: Key`, with a tests/fuzz/FuzzKey.cpp) or why none needs to (`// not fuzzed: why`);
//              and the JSON library is included with its checks alone, by <json.hpp> (include/Strata/Json.h); the server
//              reads a request's body through ReadBody alone, which counts it, and says of all other JSON what it is
//   marks      where logins, access and the server decide, an `// untested: why` names the breaks it speaks of, or it would
//              set aside every one of its line (`// untested (never so; > as >=): why`)
//   names      no C++ outside the tests has a name of one or two letters, or one that tools/lists/renamed.txt
//              changed to a clearer one; those there were when the rule came are in tools/lists/short-names.txt
//   parts      no part of the framework uses one that is built on it (tools/parts.mjs)
//   unused     every function, type and key of the host, the SDK and the apps, every export and style class of
//              the client is used by something, and a file that names a namespace for its texts has one (tools/unused.mjs)
//   open       OPEN.md, the one list of what is not done, is in step with ROADMAP.md; a new problem says its state
//   fixed      a problem ROADMAP.md calls Fixed names no test or fuzz target the tree lacks; one whose fix is on a branch
//              or in a commit that is not in this line is named beside the check, and is open in OPEN.md (tools/fixed.mjs)
//   plan       PLAN.md has one thing under way, a stage for every heading of OPEN.md, and a name for every item of its work
//   interface  Abi.h was only added to since the interfaces in tests/released, so apps in use run as they are
//   versions   nothing docs/STABILITY.md promises was taken away without its word in CHANGES.md, or before its time, and
//              docs/VERSIONS.md, what each version changed, is in step (tools/versions.mjs)
//   frozen     in an app lane (branch app/<name>) nothing but its apps and their tests changed: the engine is read-only
//              while apps are made, and the engine agent changes it (tools/frozen.mjs)
//   pinned     the code in third_party is the release each library was taken in as, file by file, and the web client's
//              packages are exact versions from the npm registry with their checksums, none running a script (tools/pinned.mjs)
//   size       no file of the host, the SDK, the apps, the tools or the client is longer than 1500 lines, but
//              those listed in tools/lists/long-files.txt, which were when the rule came: none is added, none grows
//   client     the web client's unit tests pass
//   editors    the unit tests of the editors apps bring themselves pass (tests/apps/*.test.mjs, client/tests/client-loader.mjs)
//   tools      the tools' own JavaScript tests pass (tools/tests)
// With --all:
//   build      the web client builds; the C++ builds and its tests pass, in memory and,
//              when STRATA_TEST_POSTGRES and STRATA_PG_ROOT are set, on PostgreSQL
//   noticed    every line of C++ changed since the last commit, or since the one named by --since <commit>, is broken in
//              every way there is, and some test notices each time (tools/noticed.mjs): code without a test that watches it
//              stops here. Where no such line changed it says that nothing was broken: then nothing was asked either
//   outside    what each compiler here says of the headers in third_party, which the builds read as other people's: counted
//              by name, none of it stops (tools/outside.mjs); it fails when a header could not be read
//   screens    every screen of the web client, opened in a browser as each kind of user (tools/journeys/screens.mjs)
//   texts      each app's template of texts (i18n/<app>.pot) holds exactly the texts the code has now; English only
//              for now (the owner, 2026-12-15), so no language is checked for being complete
//   sanitize   host, apps and tests built with the sanitizers (address with cl; address and
//              undefined behaviour with clang-cl), the whole suite run under each, and a planted
//              bug caught by each (tools/test.ps1 -Sanitize)
//   protect    the built programs and app libraries carry the protections in their file headers
//              (dumpbin), every object file records the compiler's switches, and strata_probe,
//              which breaks each rule on purpose, is stopped; each proof is first shown to fail
//              on strata_probe_bare, built with no protection
//   fuzz       every reader of outside text gets random inputs for 30 seconds under AddressSanitizer
//              (tools/fuzz.ps1), starting from every input kept for it; a find fails the check
//
// It also prints the biggest files and longest functions (tests included),
// and where the code is marked as worth making faster.
import { spawnSync } from 'node:child_process'
import { existsSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'

import { marksTooWide, probe } from './breaks.mjs'
import { hushingComments, lint } from './eslint.mjs'
import { fixedNote, fixedProblems } from './fixed.mjs'
import { frozenProblems } from './frozen.mjs'
import { interfaceProblems } from './interface.mjs'
import { clangFormat, cppSymbols, crypticNames, filesLike, fuzzInput, hasNotes, isCpp, isScript, projectFiles, purposeOf, read, readNote, root, toolsetBin } from './lib.mjs'
import { partProblems } from './parts.mjs'
import { pinnedProblems } from './pinned.mjs'
import { STORE_READ_METHODS, declaredMethods, handWrittenMemory, heapSorts, methodSignatureProblems, partsLeftOut, programEndings, readsOutsideText, shownListProblems, silencedWarningProblems, storeMethodProblems, storeReadMethods, typesDefinedTwice, uncountedReads, unlistedTestProblems, unmarkedReads, unmarkedSystemWork, unregisteredModels, viewsOfListsGone, wholeStructuresAsBytes } from './rules.mjs'
import { SHOWN_LIST } from './shown.mjs'
import { unusedCpp, unusedInClient, unusedNamespaces } from './unused.mjs'
import { versionProblems } from './versions.mjs'

const all = process.argv.includes('--all')
const files = projectFiles()
const results = []
// The first lines of a list, and how many it leaves out: a cut nobody is told of reads like the whole list.
const firstOf = (lines, most) => (lines.length > most ? [...lines.slice(0, most), `and ${lines.length - most} more`] : lines)
const report = (name, found, note = '') => {
  // The whole check says that everything was looked at: what it had to leave out is a failure there, not a skip.
  const problems = all ? [...found, ...partsLeftOut(note).map((part) => `left out, which --all may not: ${part}`)] : found
  results.push({ name, ok: problems.length === 0, problems, note })
  if (all) {
    // The long run says each part as it ends: if a later part stops the script, what came before is not lost.
    console.log(`${problems.length ? 'FAIL' : 'ok  '}  ${name}`)
    for (const problem of firstOf(problems, 30)) {
      console.log(`        ${problem}`)
    }
  }
}

// ---- index ------------------------------------------------------------------------------
{
  const run = spawnSync(process.execPath, [join(root, 'tools/index.mjs'), '--check'], { encoding: 'utf8' })
  report('index', run.status === 0 ? [] : run.stdout.trim().split('\n'))
}

// ---- open -------------------------------------------------------------------------------
// OPEN.md lists everything in ROADMAP.md that is not done; a list given to the owner is read from it.
{
  const run = spawnSync(process.execPath, [join(root, 'tools/open.mjs'), '--check'], { encoding: 'utf8' })
  report('open', run.status === 0 ? [] : run.stdout.trim().split('\n'))
}

// ---- fixed ------------------------------------------------------------------------------
report('fixed', fixedProblems(), fixedNote())

// ---- plan -------------------------------------------------------------------------------
// PLAN.md, the whole project on one page: one thing under way, and every open item and heading placed in a stage.
{
  const run = spawnSync(process.execPath, [join(root, 'tools/plan.mjs')], { encoding: 'utf8' })
  report('plan', run.status === 0 ? [] : run.stdout.trim().split('\n'))
}

// ---- interface --------------------------------------------------------------------------
report('interface', interfaceProblems())

// ---- versions ---------------------------------------------------------------------------
report('versions', versionProblems())

// ---- frozen -----------------------------------------------------------------------------
report('frozen', frozenProblems())

// ---- pinned -----------------------------------------------------------------------------
report('pinned', pinnedProblems())

// ---- private ----------------------------------------------------------------------------
{
  // Written in pieces so that this file does not find itself.
  const slash = '[\\\\/]'
  const patterns = [new RegExp(`[A-Za-z]:${slash}Users${slash}`, 'u'), new RegExp(`${slash}home${slash}[a-z]`, 'u'), new RegExp(`App${'Data'}${slash}`, 'u'), new RegExp(`${slash}Users${slash}[A-Za-z]`, 'u')]
  const problems = []
  for (const file of files) {
    read(file)
      .split('\n')
      .forEach((line, at) => {
        if (patterns.some((pattern) => pattern.test(line))) {
          problems.push(`${file}:${at + 1} names a folder of the computer it was written on`)
        }
      })
  }
  report('private', problems)
}

// ---- docs -------------------------------------------------------------------------------
{
  const problems = []
  const readme = read('README.md')
  const roadmap = hasNotes ? readNote('ROADMAP.md') : ''
  const version = /#define STRATA_ABI_VERSION (\d+)[uU]/u.exec(read('include/Strata/Abi.h'))
  if (!version) {
    problems.push('include/Strata/Abi.h: STRATA_ABI_VERSION was not found')
  } else if (!new RegExp(`interface version[^\\n]{0,40}\\b${version[1]}\\b`, 'iu').test(readme) && !new RegExp(`version ${version[1]}\\b`, 'u').test(readme)) {
    problems.push(`README.md does not say the interface version is ${version[1]}`)
  }
  // Sections that hold what the project's owner decided or asked for: an edit must never drop them.
  for (const heading of ['## Security', '## After phase 8', '## Decisions', '## Phase 9', '## Phase 10']) {
    if (hasNotes && !roadmap.split('\n').some((line) => line.startsWith(heading))) {
      problems.push(`ROADMAP.md has lost its "${heading}" section`)
    }
  }
  for (const file of files.filter((name) => name.endsWith('.md'))) {
    // Code is not prose: a lambda written [](...) is not a link.
    const text = read(file).replace(/```[\s\S]*?```/gu, '').replace(/`[^`\n]*`/gu, '')
    for (const link of text.matchAll(/\]\(([^)#\s]+)(#[^)]*)?\)/gu)) {
      if (/^[a-z]+:/u.test(link[1])) {
        continue
      }
      if (!existsSync(join(root, dirname(file), link[1]))) {
        problems.push(`${file} links to ${link[1]}, which does not exist`)
      }
    }
  }
  report('docs', problems)
}

// ---- comments ---------------------------------------------------------------------------
{
  const described = files.filter((file) => /\.(h|cpp|js|mjs|vue|css|py|ps1|bat|xml)$/u.test(file) && !fuzzInput(file))
  report(
    'comments',
    described.filter((file) => !purposeOf(file, read(file))).map((file) => `${file} does not open with a comment saying what it is for`),
    `${described.length} files`,
  )
}

// ---- apps -------------------------------------------------------------------------------
{
  const problems = []
  const manifests = files.filter((file) => /^apps\/[^/]+\/app\.json$/u.test(file))
  for (const manifest of manifests) {
    const folder = dirname(manifest)
    let app
    try {
      app = JSON.parse(read(manifest))
    } catch (failure) {
      problems.push(`${manifest} is not JSON: ${failure.message}`)
      continue
    }
    for (const data of app.data || []) {
      if (!existsSync(join(root, folder, data))) {
        problems.push(`${manifest} lists ${data}, which does not exist`)
      }
    }
    problems.push(...unregisteredModels(files.filter((file) => file.startsWith(`${folder}/`) && isCpp(file)).map((file) => ({ file, text: read(file) }))))
    for (const listed of files.filter((file) => file.startsWith(`${folder}/`) && /\/(data|views)\/[^/]+\.(xml|csv)$/u.test(file))) {
      if (!(app.data || []).includes(listed.slice(folder.length + 1))) {
        problems.push(`${listed} is not listed in ${manifest}, so it is never loaded`)
      }
    }
  }
  const methods = files.filter((file) => /^(src|apps|include)\/.*\.(cpp|h)$/u.test(file)).flatMap((file) => declaredMethods(file, read(file)))
  problems.push(...methodSignatureProblems(methods))
  report('apps', problems, `${manifests.length} apps, ${methods.length} methods`)
}

// ---- access -----------------------------------------------------------------------------
// The host's code outside the stores reads storage only through the checked paths. Every direct
// read says, in a comment starting "access:" on its line or one of the three above, which check
// covers it or why none applies, so a new read cannot slip in unseen.
{
  const problems = []
  const host = filesLike(/^(src\/(?!storage\/)|apps\/base\/).*\.cpp$/u) // base is built into the host
  const storeHeader = read('src/storage/Store.h')
  const readMethods = storeReadMethods(storeHeader)
  problems.push(...storeMethodProblems(storeHeader))
  let reads = 0
  for (const file of host) {
    const text = read(file)
    reads += (text.match(/\/\/ access:/gu) || []).length
    problems.push(...unmarkedReads(file, text, readMethods))
  }
  // The rule is shown to work: every IStore read it lists, on either store, is caught with no comment; with one it is not.
  const readBy = (method) => `void F()\n{\n\tauto Rows = Env->Store().${method}(Table, Ids, Columns);\n}`
  const marked = (text) => text.replace('\tauto', '\t// access: none, a probe\n\tauto')
  if (
    readMethods.length !== STORE_READ_METHODS.length ||
    readMethods.some(
      (method) =>
        unmarkedReads('probe', readBy(method), readMethods).length !== 1 ||
        unmarkedReads('probe', readBy(method).replace('Env->Store()', 'Database->Connections.Schema()'), readMethods).length !== 1 ||
        unmarkedReads('probe', marked(readBy(method)), readMethods).length !== 0,
    )
  ) {
    problems.push('the rule on direct storage reads does not catch its own probe')
  }
  // The server answers for users only: its files cannot make the system's environment (Host::NewEnv()),
  // so no route can forget who it works for. What needs the system (finding a session) is Sessions.cpp's.
  const systemEnv = (file, text) =>
    text
      .split('\n')
      .map((line, at) => (/\bNewEnv\(\)/u.test(line.replace(/\/\/.*$/u, '')) ? `${file}:${at + 1} makes the system's environment: the server works for the user who is logged in (Host::NewEnvAs)` : ''))
      .filter(Boolean)
  for (const file of filesLike(/^src\/server\/.*\.(cpp|h)$/u)) {
    problems.push(...systemEnv(file, read(file)), ...unmarkedSystemWork(file, read(file)))
  }
  if (systemEnv('probe', 'auto Handle = Host::NewEnv();').length !== 1 || systemEnv('probe', 'auto Handle = Host::NewEnvAs(Who.Uid); // not NewEnv()').length !== 0) {
    problems.push('the rule on system environments in the server does not catch its own probe')
  }

  // A text from a request never becomes a name that is kept for good (problem 49): the server's files give
  // MakePermanentName() a text written in the code, and everything else goes through MakeRequestName().
  const keptNames = (file, text) =>
    text
      .split('\n')
      .map((line, at) => (/\bMakePermanentName\((?!")/u.test(line.replace(/\/\/.*$/u, '')) || /&(Detail::)?MakePermanentName\b/u.test(line) ? `${file}:${at + 1} keeps a name for good that is not written in the code: use MakeRequestName` : ''))
      .filter(Boolean)
  for (const file of filesLike(/^src\/(server|exchange)\/.*\.(cpp|h)$/u)) {
    problems.push(...keptNames(file, read(file)))
  }
  if (keptNames('probe', 'Keys.push_back(MakePermanentName(Text));').length !== 1 || keptNames('probe', 'static const st_name Tz = MakePermanentName("tz"); // MakePermanentName(Text)').length !== 0) {
    problems.push('the rule on names kept for good does not catch its own probe')
  }
  // Models no access row names are the administrators' alone: listed, so that one left out by mistake shows.
  const models = new Set()
  for (const file of filesLike(/^apps\/.*\.(h|cpp)$/u)) {
    for (const hit of read(file).matchAll(/auto _name = "([a-z0-9_.]+)"/gu)) {
      models.add(hit[1])
    }
  }
  const rows = filesLike(/^apps\/[^/]+\/security\/ir\.model\.access\.csv$/u).map(read).join('\n')
  const given = new Set([...rows.matchAll(/[,.]model_([a-z0-9_]+),/gu)].map((hit) => hit[1]))
  const bare = [...models].filter((name) => !given.has(name.replace(/\./gu, '_'))).sort()
  report('access', problems, `${reads} direct reads marked; administrators only, no access rows: ${bare.join(', ') || 'none'}`)
}

// ---- repeats ----------------------------------------------------------------------------
// A block counts as written twice when WINDOW lines in a row that say something
// (not a lone brace, not a comment) are the same in two places.
const WINDOW = 8
{
  const where = new Map()
  const sources = files.filter((file) => (isCpp(file) || isScript(file)) && !file.startsWith('tests/') && !file.startsWith('client/tests/'))
  const perFile = new Map()
  for (const file of sources) {
    const kept = []
    read(file)
      .split('\n')
      .forEach((line, at) => {
        const said = line.replace(/\/\/.*$/u, '').replace(/\s+/gu, ' ').trim()
        if (said.length >= 10 && !/^(else|break;|continue;|return;|\}|\{|\}\);?|#include .*|import .*)$/u.test(said)) {
          kept.push({ said, at: at + 1 })
        }
      })
    perFile.set(file, kept)
    for (let start = 0; start + WINDOW <= kept.length; start += 1) {
      const key = kept.slice(start, start + WINDOW).map((line) => line.said).join('\n')
      where.set(key, [...(where.get(key) || []), { file, start }])
    }
  }
  // Windows that follow each other are one block: keep the first window of each run.
  const blocks = []
  const seen = new Set()
  for (const places of where.values()) {
    if (places.length < 2) {
      continue
    }
    const [first, second] = places
    if (seen.has(`${first.file}:${first.start - 1}|${second.file}:${second.start - 1}`)) {
      seen.add(`${first.file}:${first.start}|${second.file}:${second.start}`)
      continue
    }
    seen.add(`${first.file}:${first.start}|${second.file}:${second.start}`)
    let length = WINDOW
    const one = perFile.get(first.file)
    const two = perFile.get(second.file)
    while (one[first.start + length] && two[second.start + length] && one[first.start + length].said === two[second.start + length].said && (first.file !== second.file || first.start + length < second.start)) {
      length += 1
    }
    blocks.push({ length, places: places.map((place) => `${place.file}:${perFile.get(place.file)[place.start].at}`) })
  }
  blocks.sort((left, right) => right.length - left.length)
  report(
    'repeats',
    blocks.map((block) => `${block.length} lines written ${block.places.length} times: ${block.places.join(', ')}`),
  )
}

// What readelf says on Linux of every built program and app library: a stack that never runs as code, a table of calls closed to
// writing, and the marks of checked calls and returns where the processor has them. The app built without protections must lack
// what can be left out, or the reading proves nothing. Adds what is wrong to `problems`; gives the note for the report.
function linuxProtections(builtDir, problems) {
  const said = (file) => spawnSync('readelf', ['-W', '-l', '-d', '-n', join(builtDir, file)], { encoding: 'utf8' }).stdout || ''
  const marks = {
    'data that never runs as code': (text) => /GNU_STACK .* RW +0x/u.test(text),
    'a table of calls closed to writing': (text) => /GNU_RELRO/u.test(text) && /BIND_NOW|Flags: .*NOW/u.test(text),
    ...(process.arch === 'x64' ? { 'checked calls and returns': (text) => /IBT/u.test(text) && /SHSTK/u.test(text) } : {}),
  }
  if (!existsSync(join(builtDir, 'strata'))) {
    return 'skipped: nothing is built'
  }
  const libraries = ['apps', 'fixtures'].flatMap((folder) => (existsSync(join(builtDir, folder)) ? readdirSync(join(builtDir, folder)).filter((name) => name.endsWith('.so')).map((name) => `${folder}/${name}`) : []))
  const built = ['strata', ...libraries.filter((name) => name !== 'fixtures/weak.so')]
  for (const file of built) {
    const text = said(file)
    const missing = Object.keys(marks).filter((mark) => !marks[mark](text))
    if (missing.length) {
      problems.push(`${file} lacks: ${missing.join(', ')}`)
    }
  }
  if (libraries.includes('fixtures/weak.so')) {
    const text = said('fixtures/weak.so')
    problems.push(...Object.keys(marks).slice(1).filter((mark) => marks[mark](text)).map((mark) => `${mark} is in fixtures/weak.so too: it does not show a protection`))
  }
  return `${built.length} files read with readelf`
}

// The @feat.00 value of a COFF object file, where cl records the safety switches it compiled with
// (0x100 /GS, 0x200 /sdl, 0x800 /guard:cf, 0x4000 /guard:ehcont); undefined when there is none.
// Reads the plain layout and the /bigobj one.
function objectFeatures(path) {
  const data = readFileSync(path)
  const big = data.length > 56 && data.readUInt16LE(0) === 0 && data.readUInt16LE(2) === 0xffff
  if (big && data.readUInt16LE(4) !== 2) {
    return undefined
  }
  const table = data.readUInt32LE(big ? 48 : 8)
  const count = data.readUInt32LE(big ? 52 : 12)
  const size = big ? 20 : 18
  for (let index = 0; index < count && table + ((index + 1) * size) <= data.length; index += 1) {
    const at = table + (index * size)
    if (data.toString('latin1', at, at + 8) === '@feat.00') {
      return data.readUInt32LE(at + 8)
    }
    index += data[at + size - 1]
  }
  return undefined
}

// ---- rights -----------------------------------------------------------------------------
// Nothing fails here: the tests compare the files with the product. This shows the person who commits
// what was accepted, so that a right given away is read by somebody. Also: the tool that breaks the
// code on purpose still reads it as it should.
{
  const diff = spawnSync('git', ['diff', '-U0', 'HEAD', '--', 'tests/snapshots'], { cwd: root, encoding: 'utf8' }).stdout || ''
  const changed = diff.split('\n').filter((line) => /^[+-](?![+-]{2} )/u.test(line))
  report('rights', probe(), changed.length ? `changed since the last commit:\n${changed.map((line) => `        ${line}`).join('\n')}` : 'unchanged')
}

// ---- format -----------------------------------------------------------------------------
{
  const tool = clangFormat()
  if (tool) {
    const cpp = files.filter(isCpp)
    const run = spawnSync(tool, ['--dry-run', '--Werror', ...cpp], { cwd: root, encoding: 'utf8' })
    const bad = [...new Set((run.stderr || '').split('\n').map((line) => /^(.*?):\d+:\d+: error/u.exec(line)).filter(Boolean).map((found) => found[1]))]
    report('format', bad.map((file) => `${file} is not formatted: run clang-format -i on it`), `${cpp.length} files`)
  } else {
    report('format', [], 'skipped: clang-format was not found (set CLANG_FORMAT)')
  }
}

// ---- client -----------------------------------------------------------------------------
const npm = (args) => spawnSync(process.platform === 'win32' ? 'npm.cmd' : 'npm', args, { cwd: join(root, 'client'), encoding: 'utf8', shell: process.platform === 'win32' })
if (existsSync(join(root, 'client', 'node_modules'))) {
  const run = npm(['test'])
  const passed = /pass (\d+)/u.exec(run.stdout || '')
  report('client', run.status === 0 ? [] : firstOf((run.stdout + run.stderr).split('\n').filter((line) => /not ok|✖|Error/u.test(line)), 10), passed ? `${passed[1]} tests` : '')
} else {
  // With --all the client is built and its screens walked: without its packages neither can be, and that is a failure,
  // not a skip (the walk then only said that the server stopped).
  const missing = 'client/node_modules is missing: run "npm ci" in client/ (a folder of its own, never a link to another lane\'s)'
  report('client', all ? [`${missing}; --all builds the web client and walks its screens`] : [], all ? '' : `skipped: ${missing}`)
}

// ---- editors ----------------------------------------------------------------------------
// The tests of the editors apps bring themselves, tests/apps/*.test.mjs, with the client's code and packages at hand
// (client/tests/client-loader.mjs).
{
  const tests = files.filter((file) => /^tests\/apps\/[^/]+\.test\.mjs$/u.test(file))
  if (!tests.length || !existsSync(join(root, 'client', 'node_modules'))) {
    report('editors', [], tests.length ? 'skipped: client/node_modules is missing' : 'no app has one')
  } else {
    const run = spawnSync(process.execPath, ['--import', './client/tests/client-loader.mjs', '--test', ...tests], { cwd: root, encoding: 'utf8' })
    const passed = /pass (\d+)/u.exec(run.stdout || '')
    report('editors', run.status === 0 ? [] : firstOf((run.stdout + run.stderr).split('\n').filter((line) => /not ok|✖|Error/u.test(line)), 10), passed ? `${passed[1]} tests` : '')
  }
}

// ---- tools ------------------------------------------------------------------------------
// Node's test runner takes test files or a glob, not a folder.
{
  const run = spawnSync(process.execPath, ['--test', join(root, 'tools', 'tests', '*.test.mjs')], { cwd: root, encoding: 'utf8' })
  const passed = /pass (\d+)/u.exec(run.stdout || '')
  report('tools', run.status === 0 ? [] : firstOf((run.stdout + run.stderr).split('\n').filter((line) => /not ok|✖|Error|^\s+[+-] /u.test(line)), 28), passed ? `${passed[1]} tests` : '')
}

// ---- build (with --all) -----------------------------------------------------------------
// Runs tools/test.ps1 with `args`: the result lines go to `notes`; when it fails, the lines that
// say why (and a sanitizer report's first lines) go to `problems`.
function testScript(args, problems, notes) {
  const run = spawnSync('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', join(root, 'tools', 'test.ps1'), ...args], { cwd: root, encoding: 'utf8' })
  const said = (run.stdout || '').split('\n').map((line) => line.trim()).filter(Boolean)
  // What the run lacked (tools/tests.mjs) is noted with its number; its line names the tests, and a name is no failure.
  const lack = /^(skipped|cut short) for want of [^:]+/u
  notes.push(...said.flatMap((line) => lack.exec(line)?.[0] ?? (/checks, \d+ failed|skipped|\d+ findings/u.test(line) ? line : [])))
  const lines = said.filter((line) => !lack.test(line))
  if (run.status !== 0) {
    problems.push(...firstOf(lines.filter((line) => /FAIL|error|failed|no result|went through|Sanitizer|runtime error|^#\d|^SUMMARY/u.test(line) && !/, 0 failed/u.test(line)), 25), `tools/test.ps1 ${args.join(' ')} did not pass`)
  }
}

if (all) {
  const problems = []
  const notes = []
  if (existsSync(join(root, 'client', 'node_modules'))) {
    const built = npm(['run', 'build'])
    if (built.status !== 0) {
      problems.push('the web client does not build', ...firstOf((built.stdout + built.stderr).split('\n').filter((line) => /error/iu.test(line)), 5))
    }
  }
  if (process.platform === 'win32') {
    testScript(process.argv.includes('--cross') ? ['-Cross'] : [], problems, notes)
  } else {
    notes.push('skipped: the C++ build script is for Windows so far')
  }
  report('build', problems, notes.join('; '))

  // One of the checks that are programs of their own: their last line is the result.
  const runTool = (name, args, env = process.env) => {
    const run = spawnSync(process.execPath, [join(root, 'tools', `${name}.mjs`), ...args], { cwd: root, encoding: 'utf8', env, maxBuffer: 1 << 28 })
    const lines = (run.stdout + run.stderr).split('\n').map((line) => line.trimEnd()).filter(Boolean)
    const why = lines.filter((line) => /NOT NOTICED|FAIL|error/u.test(line)).map((line) => line.trim())
    report(name, run.status === 0 ? [] : why.length ? why : lines.slice(-10), run.status === 0 ? lines[lines.length - 1] : '')
  }
  if (process.platform === 'win32') {
    const since = process.argv.includes('--since') ? process.argv[process.argv.indexOf('--since') + 1] : ''
    runTool('noticed', since ? ['--since', since] : [])
  }
  runTool('outside', [])

  // `strata gather` rewrites an app's template and keeps its .po files in line with it:
  // when that changes a file, a text was added or changed and nobody gathered since.
  const builtDir = process.env.STRATA_BUILD_DIR || join(root, 'build')
  const strata = join(builtDir, process.platform === 'win32' ? 'strata.exe' : 'strata')
  const behind = []
  let gathered = 0
  if (existsSync(strata)) {
    runTool('journeys/screens', [builtDir])
    for (const template of filesLike(/^apps\/[^/]+\/i18n\/[^/]+\.pot$/u)) {
      const folder = template.slice(0, template.indexOf('/i18n/'))
      const mine = files.filter((file) => file.startsWith(`${folder}/i18n/`))
      const before = mine.map(read)
      // Base's texts are in the host's code as well as in its own folder.
      const code = folder === 'apps/base' ? [join(root, 'src')] : []
      const run = spawnSync(strata, ['gather', join(root, folder), join(builtDir, 'apps'), ...code, '--apps-trust-folder'], { cwd: root, encoding: 'utf8' })
      gathered += 1
      if (run.status !== 0) {
        behind.push(`strata gather ${folder} failed: ${(run.stdout + run.stderr).trim().split('\n').pop()}`)
        continue
      }
      behind.push(...run.stderr.split('\n').filter((line) => line.startsWith('warning: ')).map((line) => `${folder}: ${line.trim()}`))
      mine.forEach((file, at) => {
        if (read(file) !== before[at]) {
          behind.push(`${file} was behind the code and is rewritten now: fill in what is new, then check again`)
        }
      })
    }
  }
  report('texts', behind, existsSync(strata) ? `${gathered} apps gathered` : 'skipped: nothing is built')

  // ---- analyze: every warning of two compilers, and their static analyzers ----
  {
    const found = []
    const said = []
    if (process.platform === 'win32') {
      testScript(['-Analyze'], found, said)
    } else {
      said.push('skipped: the C++ build script is for Windows so far')
    }
    report('analyze', found, said.join('; '))
  }

  // ---- sanitize ----
  {
    const found = []
    const said = []
    if (process.platform === 'win32') {
      testScript(['-Sanitize'], found, said)
    } else {
      said.push('skipped: the C++ build script is for Windows so far')
    }
    report('sanitize', found, said.join('; '))
  }

  // ---- protect ----
  // The proof is read from the built files, not from the build's settings, and every piece of it is
  // first shown to tell the two apart: strata_probe_bare, built with no protection, must lack each
  // mark and let each rule through, or that mark or rule proves nothing. It expects every
  // protection cl has: each stays on by default.
  //   file headers (dumpbin): control-flow guard, exception-continuation guard, shadow stack, address
  //     randomisation, no-execute, in every program and app library
  //   object files: every one of every target (the static libraries strata_core and strata_server
  //     included) was compiled with /GS, /sdl, /guard:cf and /guard:ehcont; the linker sets the
  //     header's marks whatever its objects were compiled with
  //   strata_probe: overruns a stack buffer onto /GS's check value, returns somewhere else (the
  //     shadow stack), indexes past a vector (the hardened library, which leaves no other mark),
  //     calls into the middle of a function (control-flow guard), reads through a deleted pointer
  //     (/sdl spoils it); each must be stopped by Windows' fail-fast (0xC0000409), /sdl's by the
  //     spoiled pointer (0xC0000005)
  {
    const found = []
    let note
    const msvc = process.platform === 'win32' ? toolsetBin() : ''
    const dumpbin = msvc ? join(msvc, 'dumpbin.exe') : ''
    if (process.platform !== 'win32') {
      note = linuxProtections(builtDir, found)
    } else if (!existsSync(dumpbin)) {
      note = 'skipped: dumpbin was not found'
    } else if (existsSync(strata)) {
      // Built without the protections on purpose: the probe that shows what they prevent, and the app a server refuses.
      const bares = { 'fixtures/strata_probe_bare.exe': 'strata_probe_bare', 'fixtures/weak.dll': 'fx_weak' }
      const unguarded = Object.values(bares)
      const marks = ['Dynamic base', 'NX compatible', 'High Entropy Virtual Addresses', 'Control Flow Guard', 'CET compatible', 'EH Continuation table present']
      const header = (file) => spawnSync(dumpbin, ['/nologo', '/headers', '/loadconfig', join(builtDir, file)], { encoding: 'utf8' }).stdout || ''
      const built = [...['strata', 'strata_tests', 'strata_bench', 'strata_bigtable', 'strata_ops'].map((name) => `${name}.exe`), ...['apps', 'fixtures'].flatMap((folder) => (existsSync(join(builtDir, folder)) ? readdirSync(join(builtDir, folder)).filter((name) => /\.(dll|exe)$/u.test(name)).map((name) => `${folder}/${name}`) : []))].filter((file) => !bares[file])
      for (const bare of Object.keys(bares)) {
        if (!existsSync(join(builtDir, bare))) {
          found.push(`${bare} is not built`)
          continue
        }
        const unprotected = header(bare)
        found.push(...marks.filter((mark) => unprotected.includes(mark)).map((mark) => `"${mark}" is in ${bare} too: it does not show a protection`))
      }
      for (const file of built) {
        if (!existsSync(join(builtDir, file))) {
          found.push(`${file} is not built`)
          continue
        }
        const text = header(file)
        const missing = marks.filter((mark) => !text.includes(mark))
        if (missing.length) {
          found.push(`${file} lacks: ${missing.join(', ')}`)
        }
      }

      const switches = { '/GS': 0x100, '/sdl': 0x200, '/guard:cf': 0x800, '/guard:ehcont': 0x4000 }
      // Only the object files the build makes now: one left in the folder from a source file since
      // renamed or removed is linked into nothing, and says nothing about what is built.
      const ninja = join(builtDir, 'build.ninja')
      const made = existsSync(ninja) ? readFileSync(ninja, 'utf8').replace(/\\/gu, '/').toLowerCase() : null
      const objects = readdirSync(builtDir, { recursive: true })
        .map((file) => file.replace(/\\/gu, '/'))
        .filter((file) => /\.obj$/u.test(file) && /(^|\/)CMakeFiles\/[^/]+\.dir\//u.test(file) && (!made || made.includes(file.toLowerCase())))
      const lacking = {}
      for (const file of objects) {
        const [, target] = /CMakeFiles\/([^/]+)\.dir\//u.exec(file)
        const features = objectFeatures(join(builtDir, file))
        const has = Object.entries(switches).filter(([, bit]) => features !== undefined && (features & bit) === bit).map(([name]) => name)
        const wrong = unguarded.includes(target) ? has : Object.keys(switches).filter((name) => !has.includes(name))
        for (const name of wrong) {
          const key = unguarded.includes(target) ? `${name} is in ${target}'s objects too: it does not show a protection` : `${target} was compiled without ${name}`
          ;(lacking[key] ??= []).push(file.split('/').pop())
        }
      }
      found.push(...Object.entries(lacking).map(([key, names]) => `${key} (${names.slice(0, 3).join(', ')}${names.length > 3 ? ` and ${names.length - 3} more` : ''})`))
      if (!objects.some((file) => file.includes('/strata_core.dir/'))) {
        found.push('no object file of strata_core was found to read')
      }
      const stops = { stack: 0xc0000409, return: 0xc0000409, stl: 0xc0000409, guard: 0xc0000409, sdl: 0xc0000005 }
      const ended = (run) => (run.status === null ? run.signal : `0x${(run.status >>> 0).toString(16)}`)
      let enforced = true
      for (const [rule, status] of Object.entries(stops)) {
        const run = spawnSync(join(builtDir, 'fixtures', 'strata_probe.exe'), [rule], { encoding: 'utf8', timeout: 20000 })
        if (rule === 'return' && run.status === 4) {
          enforced = false
        } else if (run.status !== status) {
          found.push(`strata_probe ${rule} was not stopped (ended with ${ended(run)}, expected 0x${status.toString(16)})`)
        }
        const loose = spawnSync(join(builtDir, 'fixtures', 'strata_probe_bare.exe'), [rule], { encoding: 'utf8', timeout: 20000 })
        if (loose.status === status) {
          found.push(`strata_probe_bare ${rule} was stopped too (${ended(loose)}): the probe does not show the protection`)
        }
      }
      note = `${built.length} files, ${objects.length} object files; ${Object.keys(stops).length} rules broken on purpose${enforced ? '' : '; skipped return: this computer does not enforce the shadow stack'}`
    } else {
      note = 'skipped: nothing is built'
    }
    report('protect', found, note)
  }

  // Each fuzz target starts from every input kept for it, so this also replays them under the sanitizer.
  if (process.platform === 'win32') {
    const run = spawnSync('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', join(root, 'tools', 'fuzz.ps1'), '-Seconds', '30'], { cwd: root, encoding: 'utf8' })
    const lines = (run.stdout || '').split('\n').map((line) => line.trim()).filter(Boolean)
    report('fuzz', run.status === 0 ? [] : [...firstOf(lines.filter((line) => /FIND|error|saved:|log:/u.test(line)), 20), 'tools/fuzz.ps1 found something'], lines.filter((line) => /^fuzz: /u.test(line)).join('; '))
  } else {
    report('fuzz', [], 'skipped: the fuzz programs are built with cl so far')
  }
}

// ---- sizes: where to look ----------------------------------------------------------------
const sizes = files
  .filter((file) => isCpp(file) || isScript(file) || file.endsWith('.css'))
  .map((file) => ({ file, lines: read(file).split('\n').length }))
  .sort((left, right) => right.lines - left.lines)
const longest = []
for (const file of files.filter(isCpp)) {
  const lines = read(file).split('\n')
  for (const symbol of cppSymbols(lines.join('\n'))) {
    if (symbol.kind !== 'function') {
      continue
    }
    // The function's opening brace follows its declaration; its end is the brace at the same depth.
    const open = symbol.line + 1
    const depth = lines[open].length - lines[open].trimStart().length
    const close = lines.findIndex((line, index) => index > open && /^\}/u.test(line.trimStart()) && line.length - line.trimStart().length === depth)
    if (close > open) {
      longest.push({ file, name: `${file}: ${[...symbol.parents, symbol.name].join('::')}`, lines: close - symbol.line + 1 })
    }
  }
}
longest.sort((left, right) => right.lines - left.lines)

// With --shorter: writes the list of what was longer than its rule anew, each length as it is `now`, and never a longer one.
function shorten(listFile, head, known, now) {
  if (!process.argv.includes('--shorter')) {
    return
  }
  for (const [name, lines] of [...known]) {
    if (now.has(name)) {
      known.set(name, Math.min(lines, now.get(name)))
    } else {
      known.delete(name)
    }
  }
  writeFileSync(join(root, listFile), `${[...head, ...[...known].map(([name, lines]) => `${name} ${lines}`)].join('\n')}\n`)
}

// ---- length -----------------------------------------------------------------------------
// A function is 60 lines at the most, from its declaration to its closing brace (the owner,
// 2026-12-12); a test case is not held to it. The list holds the ones that were longer when the
// rule came, with their length: a function that is not on it, or is longer than it says, fails.
{
  const most = 60
  const listFile = 'tools/lists/long-functions.txt'
  const head = read(listFile).split('\n').filter((line) => line.startsWith('#'))
  const known = new Map(read(listFile).split('\n').filter((line) => line && !line.startsWith('#')).map((line) => [line.slice(0, line.lastIndexOf(' ')), Number(line.slice(line.lastIndexOf(' ') + 1))]))
  const now = new Map()
  for (const entry of longest.filter((one) => /^(src|include|apps|bench)\//u.test(one.file) && one.lines > most)) {
    now.set(entry.name, Math.max(entry.lines, now.get(entry.name) || 0)) // functions of one name in a file: the longest
  }
  shorten(listFile, head, known, now)
  const problems = []
  for (const [name, lines] of now) {
    if (!known.has(name)) {
      problems.push(`${name} is ${lines} lines; a function is ${most} at the most: split it`)
    } else if (lines > known.get(name)) {
      problems.push(`${name} grew from ${known.get(name)} to ${lines} lines; it was to be split, not added to`)
    }
  }
  const behind = [...known].filter(([name, lines]) => (now.get(name) || 0) < lines).map(([name]) => name)
  if (behind.length) {
    problems.push(`${listFile} is behind (${behind.slice(0, 3).join(', ')}${behind.length > 3 ? ', ...' : ''}): run node tools/check.mjs --shorter`)
  }
  report('length', problems, `${known.size} functions from before the rule are still longer than ${most} lines`)
}

// ---- size -------------------------------------------------------------------------------
// A file is 1500 lines at the most (the owner, 2026-12-12: no giant blob of code nobody can
// understand); tests are not held to it. The list holds the files that were longer when the rule
// came, with their length: a file that is not on it, or is longer than it says, fails.
{
  const most = 1500
  const listFile = 'tools/lists/long-files.txt'
  const head = read(listFile).split('\n').filter((line) => line.startsWith('#'))
  const known = new Map(read(listFile).split('\n').filter((line) => line && !line.startsWith('#')).map((line) => [line.slice(0, line.lastIndexOf(' ')), Number(line.slice(line.lastIndexOf(' ') + 1))]))
  const now = new Map()
  for (const file of files.filter((one) => /^(src|include|apps|bench|tools|client\/src)\/.*\.(cpp|h|mjs|js|vue|css|ps1)$/u.test(one))) {
    const lines = read(file).split('\n').length - 1
    if (lines > most) {
      now.set(file, lines)
    }
  }
  shorten(listFile, head, known, now)
  const problems = []
  for (const [name, lines] of now) {
    if (!known.has(name)) {
      problems.push(`${name} is ${lines} lines; a file is ${most} at the most: split it by subject`)
    } else if (lines > known.get(name)) {
      problems.push(`${name} grew from ${known.get(name)} to ${lines} lines; it was to be split, not added to`)
    }
  }
  const behind = [...known].filter(([name, lines]) => (now.get(name) || 0) < lines).map(([name]) => name)
  if (behind.length) {
    problems.push(`${listFile} is behind (${behind.slice(0, 3).join(', ')}${behind.length > 3 ? ', ...' : ''}): run node tools/check.mjs --shorter`)
  }
  report('size', problems, `${known.size} files from before the rule are still longer than ${most} lines`)
}

// ---- memory -----------------------------------------------------------------------------
{
  const allowed = new Set(read('tools/lists/own-memory.txt').split('\n').filter((line) => line && !line.startsWith('#')).map((line) => line.split(' ')[0]))
  const problems = []
  for (const file of files.filter((one) => /^(src|apps|include)\/.*\.(cpp|h)$/u.test(one) && !allowed.has(one))) {
    problems.push(...handWrittenMemory(file, read(file)), ...viewsOfListsGone(file, read(file)))
  }
  for (const file of allowed) {
    if (!files.includes(file)) {
      problems.push(`tools/lists/own-memory.txt names ${file}, which is not there`)
    }
  }
  report('memory', problems)
}

// ---- bytes ------------------------------------------------------------------------------
report('bytes', files.filter((file) => /^(src|apps|include)\/.*\.(cpp|h)$/u.test(file)).flatMap((file) => wholeStructuresAsBytes(file, read(file))))

// ---- warnings ---------------------------------------------------------------------------
{
  const spoken = files.filter((file) => (isCpp(file) || /\.(c|cmake|ps1|cmd|bat|sh|yml|yaml)$|CMakeLists\.txt$|(^|\/)(CMakePresets\.json|Dockerfile[^/]*|\.clang-tidy)$|^tools\/\w+\.mjs$/u.test(file)) && !file.startsWith('third_party/') && file !== 'tools/rules.mjs') // rules.mjs holds every spelling itself
  report('warnings', [...shownListProblems(read(SHOWN_LIST)), ...silencedWarningProblems(spoken.map((file) => ({ file, text: read(file) }))), ...spoken.filter(isCpp).flatMap((file) => heapSorts(file, read(file)))])
}

// ---- eslint -----------------------------------------------------------------------------
{
  const hushed = hushingComments(files.filter((file) => /\.(js|mjs|vue)$/u.test(file)).map((file) => ({ file, text: read(file) })))
  const { missing, problems, count, files: looked, shown } = lint()
  if (missing) {
    report('eslint', [...hushed, ...(all ? [missing] : [])], `skipped: ${missing}`)
  } else {
    report('eslint', [...hushed, ...problems], `${count ? `${count} findings in ` : ''}${looked} files${shown?.places ? `; shown in this release only: ${shown.places} places of ${shown.rules} rules` : ''}`)
  }
}

// ---- endings ----------------------------------------------------------------------------
report('endings', files.filter((file) => /^src\/.*\.(?:cpp|h)$/u.test(file)).flatMap((file) => programEndings(file, read(file))))

// ---- listed -----------------------------------------------------------------------------
report('listed', unlistedTestProblems(read('CMakeLists.txt'), files.filter((file) => file.startsWith('tests/')).map((file) => ({ file, text: read(file) }))))

// ---- sql --------------------------------------------------------------------------------
// A statement reaches PostgreSQL only as an FSql (src/storage/PostgresSql.h), which the compiler lets be made of nothing
// but written text, names and texts quoted by libpq, numbers and parameter places. What keeps that whole: only the
// connection calls the libpq functions that send SQL, and only PostgresSql.h the ones that quote; FSql has no friend
// that could make one of other text, nor a way to turn other text into one.
{
  const sends = /\bPQ(exec|execParams|prepare|execPrepared|sendQuery|sendQueryParams|sendPrepare|sendQueryPrepared|putCopyData)\s*\(/u
  const opens = /\bPQ(connect\w*|setdb\w*|resetStart|ping\w*)\s*\(/u // one place says how: encrypted and checked to another computer (516)
  const quotes = /\bPQ(escapeIdentifier|escapeLiteral|escapeString|escapeStringConn|escapeBytea|escapeByteaConn)\s*\(/u
  const sender = new Set(['src/storage/PostgresConnection.cpp', 'src/storage/PostgresConnection.h'])
  const problems = []
  for (const file of files.filter((one) => /^(src|apps|include)\/.*\.(cpp|h)$/u.test(one))) {
    read(file)
      .split('\n')
      .forEach((line, at) => {
        const code = line.replace(/\/\/.*$/u, '').replace(/"(?:[^"\\]|\\.)*"/gu, '""')
        if (sends.test(code) && !sender.has(file)) {
          problems.push(`${file}:${at + 1} sends SQL to PostgreSQL itself: go through FPostgresConnection, which takes only FSql`)
        }
        if (opens.test(code) && !sender.has(file)) {
          problems.push(`${file}:${at + 1} connects to PostgreSQL itself: FPostgresConnection does, encrypted where it has to be`)
        }
        if (quotes.test(code) && file !== 'src/storage/PostgresSql.h') {
          problems.push(`${file}:${at + 1} quotes for SQL by itself: FSql::Name and FSql::Quoted do`)
        }
        if (/\bFSqlView\s+\w+\s*(?:=(?!=)|;|\{|\()/u.test(code)) {
          problems.push(`${file}:${at + 1} keeps an FSqlView, which may outlive the text it reads: keep an FSql`)
        }
      })
  }
  const kind = read('src/storage/PostgresSql.h')
  if (/\bfriend\s+(class|struct)\b/u.test(kind)) {
    problems.push('src/storage/PostgresSql.h: FSql has a friend, which could make SQL of any text')
  }
  const fromAnyText = /\bF(?:Sql(?:View)?|WrittenSql)\s*\(\s*(?:const\s+)?std::(?:string|string_view)/u.test(kind)
  const fromWritten = ['FSqlView', 'FWrittenSql'].every((one) => kind.includes(`consteval ${one}(const char*`))
  if (fromAnyText || !fromWritten || /(?<!consteval )\bF(?:Sql(?:View)?|WrittenSql)\(const char\*/u.test(kind)) {
    problems.push('src/storage/PostgresSql.h: SQL can be made of any text')
  }
  report('sql', problems)
}

// ---- single -----------------------------------------------------------------------------
// The host and its tests are one program, and each app one of its own. What the tests are given to load, and the copies of
// earlier interfaces, are built apart.
{
  const programOf = (file) => (file.startsWith('apps/') && !file.startsWith('apps/base/') ? file.split('/')[1] : 'the host and its tests')
  const built = filesLike(/^(src|include|apps|tests\/(?!fixtures\/|released\/)).*\.(cpp|h)$/u)
  report('single', typesDefinedTwice(built.map((file) => ({ program: programOf(file), file, text: read(file) }))))
}

// ---- readers ----------------------------------------------------------------------------
// Text from outside is read through the JSON and XML libraries in a few places; each says which fuzz target sends it
// such text, so a new reader is not added without one being thought of (314). Readers written by hand (mail, CSV, .po,
// dates, pictures) have targets of their own, which the check cannot find by itself.
{
  const problems = []
  for (const file of files.filter((one) => /^(src|apps|include)\/.*\.(cpp|h)$/u.test(one))) {
    const lines = read(file).split('\n')
    lines.forEach((line, at) => {
      if (!readsOutsideText(line)) {
        return
      }
      const said = /\/\/ (fuzzed: (\w+)|not fuzzed( here)?: \S)/u.exec(lines[at - 1] || '')
      if (!said) {
        problems.push(`${file}:${at + 1} reads JSON or XML: say on the line above which fuzz target reaches it (// fuzzed: Key) or why none needs to (// not fuzzed: why)`)
      } else if (said[2] && !files.includes(`tests/fuzz/Fuzz${said[2]}.cpp`)) {
        problems.push(`${file}:${at} names the fuzz target ${said[2]}, but there is no tests/fuzz/Fuzz${said[2]}.cpp`)
      }
    })
  }
  for (const file of files.filter((one) => /^src\/(server|databases)\/.*\.(cpp|h)$/u.test(one))) {
    problems.push(...uncountedReads(file, read(file)))
  }
  for (const file of files.filter((one) => /\.(cpp|h)$/u.test(one) && one !== 'include/Strata/Json.h' && /#\s*include\s*[<"]nlohmann\//u.test(read(one)))) {
    problems.push(`${file} takes the JSON library in without its checks, so a name that is not there reads stray memory: #include <json.hpp>`)
  }
  report('readers', problems)
}

// ---- marks ------------------------------------------------------------------------------
report('marks', files.filter((one) => /^src\/(login|access|server)\/.*\.(cpp|h)$/u.test(one)).flatMap((file) => marksTooWide(read(file)).map(({ line, whats }) => `${file}:${line} its "// untested:" names none of the ways the line is broken (${whats.join('; ')}): name those the reason speaks of`)))

// ---- names ------------------------------------------------------------------------------
// A name says what the thing does or holds (the owner, 2026-12-12). What can be checked of that: a cryptic
// name that was changed stays away, and no new one of one or two letters is made. The words anybody can read
// ("Id", "At") and the places that had a short name when the rule came are in the list, which may only shrink.
{
  const listFile = 'tools/lists/short-names.txt'
  const lines = read(listFile).split('\n').filter(Boolean)
  const plain = new Set(lines.filter((line) => line.startsWith('word ')).map((line) => line.split(' ')[1]))
  const known = new Set(lines.filter((line) => !/^(#|word )/u.test(line)))
  const renames = read('tools/lists/renamed.txt').split('\n').filter((line) => line && !line.startsWith('#')).map((line) => line.split(' '))
  const now = new Map()
  for (const file of files.filter((one) => /^(src|include|apps|bench|tests)\/.*\.(cpp|h)$/u.test(one))) {
    for (const [name, better] of crypticNames(file, read(file), renames, plain)) {
      if (better || !file.startsWith('tests/')) {
        now.set(`${file}: ${name}`, better)
      }
    }
  }
  const gone = [...known].filter((name) => !now.has(name))
  if (process.argv.includes('--shorter') && gone.length) {
    writeFileSync(join(root, listFile), `${lines.filter((line) => !gone.includes(line)).join('\n')}\n`)
  }
  const problems = [...now].filter(([name]) => !known.has(name)).map(([name, better]) => (better ? `${name} was changed to ${better}` : `${name} says nothing: use a name that says what it holds`))
  if (gone.length && !process.argv.includes('--shorter')) {
    problems.push(`${listFile} is behind (${gone.slice(0, 3).join(', ')}): run node tools/check.mjs --shorter`)
  }
  report('names', problems, `${known.size} short names from before the rule are left`)
}

// ---- parts ------------------------------------------------------------------------------

report('parts', partProblems())

// ---- unused -----------------------------------------------------------------------------
// Code nobody uses goes, instead of being kept for later (the owner, 2026-12-12: no bloat).
report('unused', [...unusedCpp(), ...unusedInClient(), ...unusedNamespaces()])

// ---- say it -----------------------------------------------------------------------------
console.log('')
for (const result of results) {
  console.log(`${result.ok ? 'ok  ' : 'FAIL'}  ${result.name.padEnd(8)} ${result.note}`)
  for (const problem of firstOf(result.problems, 30)) {
    console.log(`        ${problem}`)
  }
  if (result.problems.length > 25) {
    console.log(`        ... and ${result.problems.length - 25} more`)
  }
}
const total = sizes.reduce((sum, entry) => sum + entry.lines, 0)
console.log(`\nsize: ${total.toLocaleString('en')} lines of code in ${sizes.length} files (tests included)`)
console.log(`  biggest files:     ${sizes.slice(0, 5).map((entry) => `${entry.file} ${entry.lines}`).join(', ')}`)
console.log(`  longest functions: ${longest.slice(0, 5).map((entry) => `${entry.name} ${entry.lines}`).join(', ')}`)
// Places marked as worth making faster (a comment starting "speed:"), by file: listed in ROADMAP.md, "Speed".
const marks = files.filter(isCpp).map((file) => ({ file, count: (read(file).match(/\/\/ speed:/gu) || []).length })).filter((entry) => entry.count)
console.log(`  marked for speed:  ${marks.map((entry) => `${entry.file} ${entry.count}`).join(', ') || 'none'}`)
const failed = results.filter((result) => !result.ok)
console.log(failed.length ? `\n${failed.length} check(s) failed: ${failed.map((result) => result.name).join(', ')}` : '\nall checks passed')
process.exitCode = failed.length ? 1 : 0
