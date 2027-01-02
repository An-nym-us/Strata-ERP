// What Strata promised in each version it released (docs/STABILITY.md), held against what it does now. The program itself writes
// the promise out as text (tests/whole/PromiseTests.cpp, into tests/snapshots/promised-*.txt); tests/versions/<version> keeps it
// as it was at each release, with a settings file and a small database of that day, which today's program has to take.
//
//   node tools/versions.mjs            say what is broken without a word in CHANGES.md, or sooner than promised
//   node tools/versions.mjs --write    write docs/VERSIONS.md, what each version changed
//   node tools/versions.mjs --release <strata program> <connection>   keep this version: a folder in tests/versions with its promise,
//                                      its settings file and the database there, one made for it (its people, passwords and keys
//                                      are left out). Then raise StrataVersion (src/basics/Version.h)
//
// A released version is never changed. What came since needs the next number: a patch adds nothing, a minor only adds, a major
// may take away what a version released a year before or longer said is deprecated. A release from before there were numbers has its
// day for a name, and what changed since it needs its word in CHANGES.md alone.
import { execFileSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

import { read, root } from './lib.mjs'

const held = join(root, 'tests', 'versions')
const lists = ['names', 'settings', 'requests', 'parts'].map((name) => `tests/snapshots/promised-${name}.txt`)
const page = 'docs/VERSIONS.md'

const linesOf = (text) => text.split(/\r?\n/u).filter(Boolean)
const numbersOf = (version) => (/^\d+\.\d+\.\d+$/u.test(version) ? version.split('.').map(Number) : [-1, 0, 0]) // named by its day: before all numbers
const isOlder = (left, right) => {
  const [one, other] = [numbersOf(left), numbersOf(right)]
  const at = one.findIndex((number, index) => number !== other[index])
  return at < 0 ? left < right && one[0] < 0 : one[at] < other[at]
}

// What a line of the promise is about: "field sale.order.name", "option http_port", "route /api/files".
export function thingOf(line) {
  const [kind, name, address] = line.split(' ')
  return kind === 'request' ? `route ${address}` : `${kind} ${name}`
}

const nameOf = (thing) => thing.slice(thing.indexOf(' ') + 1)
// The model a field or a method is of, and the screen a part is of, as a thing; the thing itself for any other.
const wholeOf = (thing) => (/^(field|method) /u.test(thing) ? `model ${nameOf(thing).slice(0, nameOf(thing).lastIndexOf('.'))}` : thing.replace(/^part ([^/]+)\/.*$/u, 'view $1'))
// A screen and its parts may go in any version: what held on to them is left out and told, so a word is enough.
const isOfScreen = (thing) => /^(part|view) /u.test(thing)

// The lines of `before` that are no longer so and hurt whoever relies on them, and the lines that came. A number that may be
// lower or higher than before hurts nobody.
export function between(before, now) {
  const [was, is] = [new Set(before), new Set(now)]
  const numbers = Object.fromEntries(now.map((line) => /^(option \S+ (?:from|to)) (-?\d+)$/u.exec(line)).filter(Boolean).map(([, what, number]) => [what, Number(number)]))
  const isWider = (line) => {
    const [, what, number] = /^(option \S+ (?:from|to)) (-?\d+)$/u.exec(line) || []
    return what in numbers && (what.endsWith(' to') ? numbers[what] >= Number(number) : numbers[what] <= Number(number))
  }
  return {
    lost: before.filter((line) => !line.startsWith('deprecated ') && !is.has(line) && !isWider(line)),
    came: now.filter((line) => !was.has(line)),
  }
}

// The things the promise says will go: {"field a.b": {goes, instead}}.
const goingIn = (lines) => Object.fromEntries(lines.map((line) => /^deprecated (\S+ \S+) until (\S+): (.*)$/u.exec(line)).filter(Boolean).map(([, thing, goes, instead]) => [thing, { goes, instead }]))

// The part of CHANGES.md about one version: every heading that begins with its number.
export function wordsFor(version, changes) {
  return changes.split(/^(?=## )/mu).filter((part) => part.startsWith(`## ${version}`) && !/[\d.]/u.test(part[3 + version.length])).join('')
}

const yearBefore = (day) => `${Number(day.slice(0, 4)) - 1}${day.slice(4)}`

// What is wrong with what `now` says will go: a sentence each.
function goingProblems(now) {
  const problems = []
  const things = new Set(now.lines.map(thingOf))
  const [major] = numbersOf(now.version)
  for (const [thing, { goes }] of Object.entries(goingIn(now.lines))) {
    if (!things.has(thing)) {
      problems.push(`src/basics/Version.cpp: "${thing}" is said to go, and there is none (say it as the promise does: "field sale.order.name", "route /api/files")`)
    }
    if (!/^\d+\.0\.0$/u.test(goes) || numbersOf(goes)[0] <= major) {
      problems.push(`src/basics/Version.cpp: "${thing}" goes in ${goes}, and only a major version after ${now.version} may take it away`)
    }
  }
  return problems
}

// What is wrong with `now` ({version, lines}) after the versions released ([{version, released, lines}], the oldest first): a
// sentence each. `changes`: CHANGES.md; `day`: today, "2027-01-31".
export function promiseProblems(earlier, now, changes, day) {
  const problems = goingProblems(now)
  const last = earlier.at(-1)
  if (!last) {
    return problems
  }
  const { lost, came } = between(last.lines, now.lines)
  if (!isOlder(last.version, now.version)) {
    return [...problems, ...(lost.length || came.length || last.version !== now.version ? [`src/basics/Version.h: ${last.version} is released and stays as it was: what came since needs a higher number than ${now.version}`] : [])]
  }
  const [was, is] = [numbersOf(last.version), numbersOf(now.version)]
  if (was[0] === is[0] && was[1] === is[1] && came.some((line) => !line.startsWith('deprecated '))) {
    problems.push(`src/basics/Version.h: ${now.version} adds to ${last.version} ("${came[0]}"), which a patch does not: raise the middle number`)
  }
  const said = wordsFor(now.version, changes)
  const isSaid = (thing) => said.includes(`\`${nameOf(thing)}\``)
  const wasSaidToGo = (thing) => earlier.some((one) => one.released <= yearBefore(day) && numbersOf(one.version)[0] < is[0] && [thing, wholeOf(thing)].some((of) => of in goingIn(one.lines)))
  const gone = new Set(lost.map(thingOf))
  for (const thing of gone) {
    const line = lost.find((one) => thingOf(one) === thing)
    if (!isSaid(thing) && !(gone.has(wholeOf(thing)) && isSaid(wholeOf(thing)))) {
      problems.push(`CHANGES.md: "${line}" was so in ${last.version} and is no longer. Mend it, or say under "## ${now.version}" what becomes of \`${nameOf(thing)}\``)
    }
    // What a hole in the security needs cannot wait a year; whoever writes that word answers for it.
    const isUrgent = said.split(/\n(?=- )/u).some((word) => word.startsWith('- **Security') && word.includes(`\`${nameOf(thing)}\``))
    if (was[0] >= 0 && !isOfScreen(thing) && !isUrgent && !(is[0] > was[0] && wasSaidToGo(thing)) && !/ unless said /u.test(line)) {
      problems.push(`"${line}": ${now.version} may not take this away: only a major version may, a year after a release said it is deprecated (src/basics/Version.cpp)`)
    }
  }
  return problems
}

// ---- docs/VERSIONS.md ----

const listed = (names) => names.map((name) => `\`${name}\``).join(', ')

// The names of some kind among the lines, grouped by the model they are of: "`res.partner`: `a`, `b`".
function byModel(things, kind) {
  const groups = {}
  for (const thing of things.filter((one) => one.startsWith(`${kind} `))) {
    (groups[nameOf(wholeOf(thing))] ||= []).push(nameOf(thing).slice(nameOf(thing).lastIndexOf('.') + 1))
  }
  return Object.entries(groups).map(([model, names]) => `\`${model}\` (${listed(names)})`).join(', ')
}

// What one version changed, in Markdown.
export function changedIn(before, now, changes, isReleased) {
  const { lost, came } = between(before.lines, now.lines)
  const had = new Set(before.lines.map(thingOf))
  const [goneThings, newThings] = [[...new Set(lost.map(thingOf))], [...new Set(came.filter((line) => !line.startsWith('deprecated ')).map(thingOf))].filter((thing) => !had.has(thing))]
  const stays = new Set(now.lines.map(thingOf))
  const newModels = newThings.filter((thing) => thing.startsWith('model '))
  const beside = newThings.filter((thing) => !newModels.includes(wholeOf(thing)))
  const told = wordsFor(now.version, changes).split(/\n(?=[^\s])/u).filter((word) => word.startsWith('- **')).map((word) => /^- .+?(?:[.:](?=\s|\*\*|$)|$)/u.exec(word.replace(/\*\*/gu, '').replace(/\[([^\]]+)\]\([^)]*\)/gu, '$1').replace(/\s+/gu, ' ').trim())[0].replace(/:$/u, '.'))
  const parts = [
    ['To know before updating', told.join('\n')],
    ['Gone', listed(goneThings.filter((thing) => !stays.has(thing)).map(nameOf))],
    ['Changed', lost.filter((line) => stays.has(thingOf(line))).map((line) => `- was: ${line}`).join('\n')],
    ['Will go', Object.entries(goingIn(came)).map(([thing, { goes, instead }]) => `- ${thing}, in ${goes}: ${instead}`).join('\n')],
    ['New models', listed(newModels.map(nameOf))],
    ['New fields', byModel(beside, 'field')],
    ['New methods', byModel(beside, 'method')],
    ['New settings', listed(beside.filter((thing) => thing.startsWith('option ')).map(nameOf))],
    ['New addresses', before.lines.some((line) => line.startsWith('request ')) ? listed(beside.filter((thing) => thing.startsWith('route ')).map(nameOf)) : ''],
  ]
  return `## ${now.version}${isReleased ? `, released ${now.released}` : ', not released yet'}\n\nSince ${before.version}:\n\n${parts.filter(([, text]) => text).map(([head, text]) => `**${head}**\n\n${text}\n`).join('\n')}`
}

function pageText(versions, changes) {
  const sections = versions.slice(1).map((now, at) => changedIn(versions[at], now, changes, Boolean(now.released)))
  return `# What each version changed

Written by \`node tools/versions.mjs --write\` from what the program says it promises ([STABILITY.md](STABILITY.md)), kept at each release in
tests/versions, and from the first sentences of what [CHANGES.md](../CHANGES.md) says of the version, which has the rest. Not edited by hand.

${sections.reverse().join('\n')}`
}

// ---- what there is on disk ----

const versionNow = () => /StrataVersion = "([^"]+)"/u.exec(read('src/basics/Version.h'))[1]

function releasedVersions() {
  return readdirSync(held).sort((left, right) => (isOlder(left, right) ? -1 : 1)).map((version) => {
    const [first, ...lines] = linesOf(readFileSync(join(held, version, 'promise.txt'), 'utf8'))
    return { version, released: first.replace('released ', ''), lines }
  })
}

const versionOnDisk = () => ({ version: versionNow(), lines: lists.flatMap((list) => linesOf(read(list))) })

function writtenPage() {
  const earlier = releasedVersions()
  const now = versionOnDisk()
  return pageText(earlier.at(-1).version === now.version ? earlier : [...earlier, now], read('CHANGES.md'))
}

// What tools/check.mjs says under "versions".
export function versionProblems() {
  const problems = promiseProblems(releasedVersions(), versionOnDisk(), read('CHANGES.md'), new Date().toISOString().slice(0, 10))
  if (!existsSync(join(root, page)) || read(page).replaceAll('\r\n', '\n') !== writtenPage()) {
    problems.push(`${page} is behind: node tools/versions.mjs --write`)
  }
  return problems
}

// ---- keeping a release ----

// The tables that hold who logged in, and with what: none of their rows is kept.
const secretTables = ['fetchmail_server', 'ir_acme_account', 'ir_acme_challenge', 'ir_certificate', 'ir_mail_server', 'ir_open_link', 'mail_mailbox', 'res_users_agent*', 'res_users_apikeys', 'res_users_history', 'res_users_passkey*', 'res_users_password_link', 'res_users_session', 'res_users_twofactor']

// A line of a dump in the pieces between its quotes, those outside a text without the name of the schema. `inText`: the line begins in one.
const withoutSchema = (line, inText) => line.replace(/\b(setval|nextval)\('public\./u, "$1('").split("'").map((part, at) => ((at % 2 === 1) === inText ? part.replace(/\bpublic\.(?!gin_trgm_ops)/gu, '') : part))

// A dump as it is kept: its statements alone, for whichever schema is current, and no password in it. What stands inside a text
// is left as it is, empty lines too. (The index over parts of a text is made with what lives in the schema public.)
export function cleanDump(dump) {
  const kept = []
  let inText = false
  for (const line of dump.replace(/'\$argon2[^']*'/gu, 'NULL').split(/\r?\n/u)) {
    if (!inText && (!line || /^(--|\\|SET |SELECT pg_catalog\.set_config|CREATE EXTENSION|COMMENT ON EXTENSION|SELECT pg_catalog\.setval\(.*, false\);)/u.test(line))) {
      continue
    }
    const parts = withoutSchema(line, inText)
    kept.push(/^ +SET search_path TO /u.test(line) ? '    SET search_path FROM CURRENT' : parts.join("'"))
    inText = inText !== (parts.length % 2 === 0)
  }
  return `${kept.join('\n')}\n`
}

// The settings file `strata config` writes, with every line in use that has a value.
export const usedSettings = (text) => text.replace(/^# (\w+ = .+)$/gmu, '$1').replace(/^# \w+ = $\r?\n/gmu, '').replaceAll('\r\n', '\n')

export function databaseOf(connection) {
  const program = process.env.STRATA_PG_ROOT ? join(process.env.STRATA_PG_ROOT, 'bin', 'pg_dump') : 'pg_dump'
  return cleanDump(execFileSync(program, ['--inserts', '--rows-per-insert=500', '--no-owner', '--no-privileges', ...secretTables.map((table) => `--exclude-table-data=${table}`), connection], { encoding: 'utf8', maxBuffer: 1 << 28 }))
}

export function settingsOf(program, folder) {
  const file = join(folder, 'strata.conf')
  execFileSync(program, ['config', file])
  writeFileSync(file, usedSettings(readFileSync(file, 'utf8')))
}

function release(program, connection) {
  const now = versionOnDisk()
  const folder = join(held, now.version)
  if (existsSync(folder)) {
    throw new Error(`${now.version} is released already`)
  }
  const problems = versionProblems()
  if (problems.length) {
    throw new Error(problems.join('\n'))
  }
  const database = databaseOf(connection)
  mkdirSync(folder)
  writeFileSync(join(folder, 'promise.txt'), [`released ${new Date().toISOString().slice(0, 10)}`, ...now.lines, ''].join('\n'))
  settingsOf(program, folder)
  writeFileSync(join(folder, 'database.sql'), database)
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  const [what, program, connection] = process.argv.slice(2)
  if (what === '--write') {
    writeFileSync(join(root, page), writtenPage())
  } else if (what === '--release') {
    release(program, connection)
    writeFileSync(join(root, page), writtenPage())
  } else {
    const problems = versionProblems()
    problems.forEach((problem) => console.log(problem))
    console.log(problems.length ? `versions: ${problems.length} broken` : 'versions: what was promised is kept')
    process.exitCode = problems.length ? 1 : 0
  }
}
