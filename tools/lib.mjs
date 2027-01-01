// What the tools share: where the project is, which files belong to it, and
// how a source file is read into its purpose and its symbols.
import { execFileSync, spawnSync } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, readdirSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

export const root = join(dirname(fileURLToPath(import.meta.url)), '..')

export const read = (file) => readFileSync(join(root, file), 'utf8').replace(/\r\n/gu, '\n')

// The owner's notes: the plan, the open list, the problems, the research and the index. They are kept beside the project,
// out of git (the owner, 2026-12-19): STRATA_NOTES names the folder, or it is Strata-notes next to the project's own.
export const notes = process.env.STRATA_NOTES || join(root, '..', 'Strata-notes')
export const hasNotes = existsSync(join(notes, 'ROADMAP.md'))
export const readNote = (file) => readFileSync(join(notes, file), 'utf8').replace(/\r\n/gu, '\n')

// A tool that only keeps the notes current has nothing to do where there are none (a fresh clone, CI): it says so and
// ends well.
export function needNotes(tool) {
  if (!hasNotes) {
    console.log(`${tool}: skipped, there are no notes at ${notes} (STRATA_NOTES names them)`)
    process.exit(0)
  }
}

// A text as it goes inside a PowerShell single-quoted string: each apostrophe is doubled, so a path
// can hold one without ending the string or changing the command.
export function powerShellLiteral(text) {
  return text.replaceAll("'", "''")
}

// A value as it goes inside code made for a page: as JSON, with the letters that could end a script or a line written by number.
export function valueInCode(value) {
  return JSON.stringify(value).replace(/[<>\u2028\u2029]/gu, (letter) => `\\u${letter.charCodeAt(0).toString(16).padStart(4, '0')}`)
}

// The names that hold one of the words of "one|two", as a command line gives them, capitals or not. They are words and no
// pattern: what somebody types can neither be refused as a pattern nor take for ever. A word that no name holds is an error:
// a mistyped one would leave out what it was meant to choose, and nobody would be told.
export function chosenBy(words, names) {
  const all = (words || '').toLowerCase().split('|')
  const holds = (name, word) => name.toLowerCase().includes(word)
  const idle = all.find((word) => !word || !names.some((name) => holds(name, word)))
  if (idle !== undefined) {
    throw new Error(idle ? `nothing here has "${idle}" in its name` : 'the words to choose by are missing')
  }
  return names.filter((name) => all.some((word) => holds(name, word)))
}

// The folder of the newest Visual Studio, or '' where there is none.
export function studio() {
  const vswhere = join(process.env['ProgramFiles(x86)'] || '', 'Microsoft Visual Studio', 'Installer', 'vswhere.exe')
  return existsSync(vswhere) ? spawnSync(vswhere, ['-all', '-latest', '-prerelease', '-property', 'installationPath'], { encoding: 'utf8' }).stdout.trim() : ''
}

// The first of `names` (versions of cl's toolsets), newest first, that begins with `wanted` and that `isRight` lets through, or ''.
export function newestToolset(names, wanted, isRight) {
  const newestFirst = names.filter((name) => name.startsWith(wanted)).sort((left, right) => right.localeCompare(left, 'en', { numeric: true }))
  return newestFirst.find((name) => isRight(name)) || ''
}

// Whether the compiler of a toolset gives cmake/CompilerTrust.cpp the right answers.
function isToolsetRight(name) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-toolset-'))
  const setUp = join(studio(), 'VC', 'Auxiliary', 'Build', 'vcvars64.bat')
  const make = `cl /nologo /std:c++20 /EHsc /O2 /sdl "${join(root, 'cmake', 'CompilerTrust.cpp')}" /Fe:trust.exe`
  const line = `"call "${setUp}" -vcvars_ver=${name} >nul && cd /d "${folder}" && ${make} && .\\trust.exe"`
  const run = spawnSync('cmd', ['/d', '/s', '/c', line], { encoding: 'utf8', windowsVerbatimArguments: true })
  rmSync(folder, { recursive: true, force: true })
  return run.status === 0
}

// The toolset of the newest Visual Studio that everything is built with: the newest whose compiler makes right programs (996), or
// the newest that begins as STRATA_TOOLSET says ("14.50"). '' where there is none. Kept in STRATA_TOOLSET for what is started from
// here: tools/build.bat reads it.
let chosenToolset
export function toolset() {
  if (chosenToolset === undefined) {
    const tools = studio() && join(studio(), 'VC', 'Tools', 'MSVC')
    const names = tools && existsSync(tools) ? readdirSync(tools) : []
    const wanted = process.env.STRATA_TOOLSET || ''
    chosenToolset = newestToolset(names, wanted, wanted ? () => true : isToolsetRight)
    process.env.STRATA_TOOLSET = chosenToolset
  }
  return chosenToolset
}

// The folder of that toolset's own programs (cl and dumpbin among them), or '' when there is none.
export function toolsetBin() {
  return toolset() && join(studio(), 'VC', 'Tools', 'MSVC', toolset(), 'bin', 'Hostx64', 'x64')
}

// One of clang's programs: `named` when there is such a one, the one on the path, or Visual Studio's; or none.
export function clangProgram(name, named) {
  const candidates = [named, name]
  if (studio()) {
    candidates.push(join(studio(), 'VC', 'Tools', 'Llvm', 'x64', 'bin', `${name}.exe`))
  }
  return candidates.find((candidate) => candidate && !spawnSync(candidate, ['--version'], { encoding: 'utf8' }).error)
}
// The clang-format to use: what CLANG_FORMAT names, or the one there is; or none.
export const clangFormat = () => clangProgram('clang-format', process.env.CLANG_FORMAT)

// The same C++ with names changed as `wanted` says (a Map, old to new). Texts, comments and #include lines are left as they are.
export function renamedCode(text, wanted) {
  const pattern = /^[ \t]*#[ \t]*include[^\n]*|R"([^\s()\\]{0,16})\([\s\S]*?\)\1"|"(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)+'|\/\/[^\n]*|\/\*[\s\S]*?\*\/|\b[A-Za-z_]\w*\b/gmu
  return text.replace(pattern, (found) => wanted.get(found) ?? found)
}

// The renames tools/lists/renamed.txt has and the state at `since` had not yet: [old, new, where] each; `where` is a
// pattern for the files it is for, when a name means something else in others.
export function renamesSince(since) {
  const listed = (text) => text.split(/\r?\n/u).filter((line) => line && !line.startsWith('#'))
  const before = spawnSync('git', ['show', `${since}:tools/lists/renamed.txt`], { cwd: root, encoding: 'utf8' })
  const old = new Set(before.status === 0 ? listed(before.stdout) : [])
  return listed(read('tools/lists/renamed.txt')).filter((line) => !old.has(line)).map((line) => line.split(' '))
}

// The renames among these that are for `file`, as a Map from old to new: one that names the file goes first.
export function renamesFor(file, renames) {
  const wanted = new Map()
  for (const [old, name, where] of renames) {
    if (where ? new RegExp(where, 'u').test(file) : !wanted.has(old)) {
      wanted.set(old, name)
    }
  }
  return wanted
}

// The names in this C++ nobody can read without its author: those tools/lists/renamed.txt changed to clearer ones
// (`renames`, each [old, new, where]) that came back, and those of one or two letters that are not in `plain`.
export function crypticNames(file, text, renames, plain) {
  const gone = renamesFor(file, renames)
  const found = new Map()
  renamedCode(text, {
    get: (word) => {
      if (gone.has(word)) {
        found.set(word, gone.get(word))
      } else if (/^[A-Z]\w?$/u.test(word) && !plain.has(word)) {
        found.set(word, '')
      }
    },
  })
  return found
}

// What stands in the way of these renames in these files ([file, text] each): a new name that a file has already.
export function renameClashes(texts, renames) {
  const said = []
  for (const [file, text] of texts) {
    const words = new Set()
    renamedCode(text, { get: (word) => void words.add(word) })
    for (const [old, name] of renamesFor(file, renames)) {
      if (words.has(old) && words.has(name)) {
        said.push(`'${name}' is in use in ${file} already, beside '${old}'`)
      }
    }
  }
  return said
}

// The state of the project at `since` with the renames made since then already in it, as a git tree: compared
// with that, a line in which only a name changed is the same line. A new name is one its files had not yet, so that nothing but a name can hide behind one.
export function renamedBaseline(since) {
  const now = renamesSince(since)
  if (!now.length) {
    return since
  }
  const git = (args, options = {}) => execFileSync('git', args, { cwd: root, encoding: 'utf8', maxBuffer: 1 << 28, ...options })
  const code = git(['ls-tree', '-r', '--name-only', since]).split('\n').filter((file) => /^(src|include|apps)\/.*\.(cpp|h)$/u.test(file)) // what is compared: the code that ships
  const texts = new Map(code.map((file) => [file, git(['show', `${since}:${file}`]).replace(/\r\n/gu, '\n')]))
  const clashes = renameClashes(texts, now)
  if (clashes.length) {
    throw new Error(`tools/lists/renamed.txt: ${clashes[0]}; choose a name that is free`)
  }
  const tool = clangFormat()
  const index = join(tmpdir(), `strata-renamed-${process.pid}`)
  const env = { ...process.env, GIT_INDEX_FILE: index }
  try {
    git(['read-tree', since], { env })
    for (const [file, text] of texts) {
      const made = renamedCode(text, renamesFor(file, now))
      if (made !== text) {
        const laid = tool ? execFileSync(tool, [`--assume-filename=${join(root, file)}`], { input: made, encoding: 'utf8', maxBuffer: 1 << 28 }) : made
        const blob = git(['hash-object', '-w', '--stdin'], { input: laid }).trim()
        git(['update-index', '--cacheinfo', `100644,${blob},${file}`], { env })
      }
    }
    return git(['write-tree'], { env }).trim()
  } finally {
    if (existsSync(index)) {
      rmSync(index)
    }
  }
}

// The areas of the project, in the order a reader should meet them.
export const AREAS = [
  ['include/Strata/sdk', 'The pieces of Sdk.h and Model.h: values, dates, records, the environment, how a class is declared. Nobody includes one by itself'],
  ['include/Strata', 'What apps and host programs include: the plain-C interface, the SDK, and BaseModels.h, which brings in the base models most apps use'],
  ['apps/base/models', "The base app's models, a file for each under Odoo's name, as apps include them: `<base/models/res_partner.h>`"],
  ['src/basics', 'What everything stands on and knows nothing of records: names, values, JSON, texts and translations, cryptography, how a number is written'],
  ['src/models', 'What a model is: what apps declare, put together into one class for each model (the registry)'],
  ['src/records', 'Records at work: read, computed, created, written and searched for one request, and their files'],
  ['src/storage', 'Where records are kept: PostgreSQL or memory, the tables, the connections'],
  ['src/swarm', 'The servers that work with one database, and which of them plans the scheduled actions'],
  ['src/mounting', 'Apps as libraries: mounted, checked, installed with their data files, upgraded, removed'],
  ['src/settings', 'The settings apps declare: read and kept for the whole database, a company or a user, and the two screens that show them'],
  ['apps/base', 'The base app, which is always there and built into the host, laid out as Odoo\'s odoo/addons/base: its models\' code, data, views, roles and words in other languages'],
  ['src/access', 'Who may do what to which record'],
  ['src/login', 'Who somebody is: passwords, two steps, passkeys, API keys, agents'],
  ['src/views', 'Screens as the apps describe them, and pages opened without a login'],
  ['src/jobs', 'Work done in the background'],
  ['src/exchange', 'Records as files and back: Excel, CSV'],
  ['src/documents', 'Printed documents'],
  ['src/live', 'What an open screen is told of changes'],
  ['src/server', 'JSON over HTTP: requests, answers, sessions, certificates'],
  ['src/commands', 'What the `strata` program can be asked to do, a file for each command'],
  ['src', 'The command line, and the header the parts still share'],
  ['apps', 'The sample apps: contacts, sale (builds on contacts), loyalty (builds on both)'],
  ['client', 'The web client (Vue): draws menus, lists and forms from what the server sends'],
  ['tests', 'The C++ test program, a folder for each subject as in src, and its fixtures'],
  ['bench', 'Speed measurements'],
  ['cmake', 'What an app needs to build against Strata, and how the host finds OpenSSL'],
  ['tools/journeys', 'The client walked through in a real browser, every screen as each kind of user'],
  ['tools', 'This index, the self-check, and the build and test scripts'],
  ['.', 'Project files'],
]

// Every file git tracks (or would track), without what was downloaded or generated.
export function projectFiles() {
  const listed = execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard'], { cwd: root, encoding: 'utf8' })
  return listed
    .split('\n')
    .filter((file) => file && existsSync(join(root, file)) && !file.startsWith('third_party/') && !file.endsWith('package-lock.json') && !/^INDEX(-symbols|-tests)?\.md$/u.test(file))
    .sort((left, right) => left.localeCompare(right))
}

// The project's files whose path matches. None is an error: a rule that looks at no file passes whatever the code says,
// as three did after the files moved into folders (2026-12-14).
export function filesLike(pattern) {
  const found = projectFiles().filter((file) => pattern.test(file))
  if (!found.length) {
    throw new Error(`a check looks for files like ${pattern} and there are none: say where they are now`)
  }
  return found
}

export function areaOf(file) {
  const found = AREAS.find(([dir]) => dir !== '.' && file.startsWith(`${dir}/`))
  return found ? found[0] : '.'
}

export const isCpp = (file) => /\.(h|cpp)$/u.test(file)
// An input kept for a fuzz target (tests/fuzz/seeds/<Key>/..., tests/fuzz/finds/<Key>/...): bytes the
// target reads, not a source file, so it opens with no comment and is listed by folder, not by name.
export const fuzzInput = (file) => /^tests\/fuzz\/(seeds|finds)\/([^/]+)\//u.exec(file)
export const isScript = (file) => /\.(js|mjs|vue)$/u.test(file)
// The code a new database's administrator logs in with the first time, in what its server said on its console; empty until it says it.
export const firstLoginCode = (said) => (/with this code as the password: ([0-9a-f]{20})/u.exec(said) || ['', ''])[1]

// The first sentence or two of a comment, on one line.
export function brief(lines, most = 170) {
  const text = lines.join(' ').replace(/\s+/gu, ' ').trim().replace(/:$/u, '.')
  if (text.length <= most) {
    return text
  }
  const cut = text.slice(0, most)
  const stop = Math.max(cut.lastIndexOf('. '), cut.lastIndexOf(': '), cut.lastIndexOf('; '))
  return stop > 60 ? cut.slice(0, stop + 1).replace(/[:;]$/u, '.') : `${cut.slice(0, cut.lastIndexOf(' '))}...`
}

// What a JSON file says of itself, where it does.
function jsonPurpose(text) {
  try {
    return JSON.parse(text).summary || JSON.parse(text).description || ''
  } catch {
    return ''
  }
}

const IS_HEADER = /^Strata\/\w+\.h$/u // the name some headers open with

// The first paragraph of a comment between /* and */, without the name of the header it stands in.
function blockPurpose(block) {
  const said = block.split('\n').map((line) => line.replace(/^\s*\*?\s?/u, '').trim())
  const from = said.findIndex((line) => line && !IS_HEADER.test(line))
  const upTo = said.findIndex((line, index) => index > from && line === '')
  return brief(said.slice(from, upTo < 0 ? said.length : upTo))
}

// The first paragraph of the comment lines that begin with `mark`, from line `start` on; what stands before them is passed over.
function linesPurpose(file, lines, start, mark) {
  const isPreamble = (line) => line.startsWith('#pragma') || line === '@echo off' || line === '' || (isScript(file) && /^import\b/u.test(line))
  const first = lines.findIndex((line, at) => at >= start && !isPreamble(line.trim()))
  const taken = []
  for (const line of first < 0 ? [] : lines.slice(first).map((one) => one.trim())) {
    const said = line.slice(mark.length).trim()
    if (!line.startsWith(mark) || (taken.length && said === '')) {
      break
    }
    if (said !== '' && !IS_HEADER.test(said)) {
      taken.push(said)
    }
  }
  return brief(taken)
}

// What a comment line of a file that is neither script nor C++ begins with.
const MARKS = { cmake: '#', ps1: '#', py: '#', txt: '#', po: '#', pot: '#', bat: 'rem ' }

// What a file is for: the comment it opens with.
export function purposeOf(file, text) {
  const lines = text.split('\n')
  const kind = file.slice(file.lastIndexOf('.') + 1)
  if (kind === 'md') {
    const title = lines.find((line) => line.startsWith('# '))
    return title ? title.slice(2) : ''
  }
  if (kind === 'json') {
    return jsonPurpose(text)
  }
  // A docstring, or lines starting with # (an Odoo manifest is one dictionary and can hold no docstring).
  const doc = kind === 'py' && /^\s*"""([\s\S]*?)(\n\n|""")/u.exec(text)
  if (doc) {
    return brief([doc[1]])
  }
  const block = (kind === 'css' ? /\/\*([\s\S]*?)\*\//u : /^\s*\/\*([\s\S]*?)\*\//u).exec(text)
  if (block) {
    return blockPurpose(block[1])
  }
  if (kind === 'xml') {
    const found = /<!--\s*([\s\S]*?)\s*-->/u.exec(text)
    return found ? brief([found[1]]) : ''
  }
  const start = kind === 'vue' ? lines.findIndex((line) => line.startsWith('<script')) + 1 : 0
  return linesPurpose(file, lines, start, MARKS[kind] || '//')
}

const CONTROL = /^(if|for|while|switch|catch|else|do|return|throw|case|default|using|typedef|namespace|template|static_assert|delete|new)\b/u

// The name a C++ declaration line declares: the word before its first bracket.
function declaredName(line) {
  const open = line.indexOf('(')
  if (open <= 0 || line.slice(0, open).includes('=') || line.slice(0, open).includes('[')) {
    return ''
  }
  const found = /(~?[A-Za-z_]\w*|operator\s*[^\s(]+|operator\(\))\s*$/u.exec(line.slice(0, open))
  return found ? found[1].replace(/\s+/gu, '') : ''
}

const lastType = (scopes, isIt = () => true) => [...scopes].reverse().find((scope) => scope.kind === 'type' && isIt(scope))
const lastModel = (scopes) => lastType(scopes, (scope) => scope.model)

// The declarations that stand on one line, in the order they are tried. `now`: the line, the one after it, how deep it stands,
// what its comment says, the types round it, and the symbols and scopes found so far. `isIt` says no where the words alone are
// not enough; `read` notes what was found.
const DECLARATIONS = [
  {
    pattern: /^#define\s+([A-Z_][A-Z0-9_]*)(\(|\s|$)/u,
    isIt: ([, name]) => !name.endsWith('_H'),
    read: ([, name], now) => now.symbols.push({ kind: 'macro', name, said: now.said }),
  },
  {
    pattern: /^(?:template\s*<.*>\s*)?(struct|class|enum class|enum|union)\s+([A-Za-z_]\w*)\b([^;]*)$/u,
    isIt: (found, now) => now.next === '{',
    read: ([, , name], now) => {
      const extended = /TExtend<\s*\w+\s*,\s*(\w+)\s*>/u.exec(now.line)
      const type = { kind: 'type', name, indent: now.indent, fields: [], methods: [], said: now.said, parents: now.parents, ...(extended && { extends: extended[1], model: true }) }
      now.symbols.push(type)
      now.scopes.push(type)
    },
  },
  {
    pattern: /^namespace\s*([\w:]*)/u,
    isIt: (found, now) => now.next === '{' || now.line.endsWith('{'),
    read: ([, name], now) => now.scopes.push({ kind: 'namespace', name, indent: now.indent }),
  },
  {
    pattern: /static constexpr auto _name = "([^"]+)"/u,
    isIt: (found, now) => now.scopes.length > 0,
    read: ([, name], now) => {
      const owner = lastType(now.scopes)
      if (owner && !name.includes('@')) {
        owner.model = name // a name with @ in it is a template the command line fills in, not a model
      }
    },
  },
  {
    pattern: /^(?:inline\s+)?(?:Strata::)?T(Method|Field)<(.*)>\s+(\w+)\{"([^"]+)"\}/u,
    isIt: () => true,
    read: ([, what, sig, name, key], now) => now.symbols.push({ kind: what === 'Method' ? 'method key' : 'field key', name, sig: `${key}: ${sig}`, said: now.said, parents: now.parents }),
  },
  {
    pattern: /^(?:Strata::)?[FT]\w*(?:<[\w:]+>)?\s+(\w+)\s*=\s*(?:Strata::)?(Char|Text|Integer|Float|Boolean|Selection|Date|Datetime|Monetary|Html|Binary|Json|Many2one|One2many|Many2many)\("([^"]+)"/u,
    isIt: (found, now) => lastModel(now.scopes),
    read: ([, , , name], now) => lastModel(now.scopes).fields.push(name),
  },
  {
    pattern: /(?:^|\s)Run\("((?:[^"\\]|\\.)*)"/u,
    isIt: () => true,
    read: ([, name], now) => now.symbols.push({ kind: 'test', name: name.replace(/\\"/gu, '"') }),
  },
]

// The declaration that ends on line `at`. It may run over several lines: its start is the last line that opened it.
function declarationTo(lines, at) {
  let whole = lines[at].trim()
  for (let back = at - 1; !declaredName(whole) && back >= 0 && at - back < 6; back -= 1) {
    const before = lines[back].trim()
    if (before === '' || /[;{}]$/u.test(before) || before.startsWith('//')) {
      break
    }
    whole = `${before} ${whole}`
  }
  return whole
}

// Notes the function whose body opens after line `at`, unless it stands inside another. `odoo`: its Odoo name, or ''.
function readFunction(lines, at, odoo, { symbols, scopes, said, parents, indent }) {
  const whole = declarationTo(lines, at)
  const name = declaredName(whole)
  if (!name || CONTROL.test(whole) || scopes.some((scope) => scope.kind === 'function')) {
    return
  }
  const sig = whole.replace(/\s+/gu, ' ').replace(/^(static|inline|virtual|explicit|constexpr|\[\[\w+\]\])\s+/gu, '')
  if (odoo && lastModel(scopes)) {
    lastModel(scopes).methods.push(odoo)
  }
  symbols.push({ kind: 'function', name, sig, said, parents, odoo, line: at })
  scopes.push({ kind: 'function', name, indent })
}

// The types, functions, model classes, method keys and tests of a C++ file.
// The code is formatted by clang-format (tabs, a brace on its own line), which
// is what lets this be read line by line instead of with a compiler.
export function cppSymbols(text) {
  const lines = text.split('\n')
  const symbols = []
  const scopes = [] // { name, indent, kind }
  let comment = []
  let odooName = ''
  for (const [at, raw] of lines.entries()) {
    const line = raw.trim()
    const indent = raw.length - raw.replace(/^\t+/u, '').length
    if (line === '') {
      comment = []
      continue
    }
    if (line !== '{') {
      while (scopes.length && indent <= scopes[scopes.length - 1].indent) {
        scopes.pop()
      }
    }
    if (line.startsWith('//')) {
      comment.push(line.replace(/^\/\/\s?/u, ''))
      continue
    }
    if (/^(template\s*<|requires\b)/u.test(line) && !/[;{]$/u.test(line)) {
      continue // belongs to the declaration on the next line, and so does the comment above it
    }
    const method = /^STRATA_(?:METHOD|CONSTRAINS|ONCHANGE)\("([^"]+)"/u.exec(line)
    if (method) {
      [, odooName] = method
      continue // the comment above belongs to the function that follows
    }
    const said = brief(comment.filter((part) => !/^\s*(class \w+\(|_name = |_inherit = )/u.test(part)), 130)
    const now = { line, next: (lines[at + 1] || '').trim(), indent, said, parents: scopes.filter((scope) => scope.kind === 'type').map((scope) => scope.name), symbols, scopes }
    const declared = DECLARATIONS.map((kind) => ({ kind, found: kind.pattern.exec(line) })).find(({ kind, found }) => found && kind.isIt(found, now))
    if (declared) {
      declared.kind.read(declared.found, now)
    } else if (now.next === '{' && /\)\s*(const)?\s*(noexcept)?\s*(override|final)?\s*$/u.test(line) && !CONTROL.test(line)) {
      readFunction(lines, at, odooName, now)
      odooName = ''
    }
    comment = []
  }
  return symbols
}

// The exports, functions, components and tests of a JavaScript or Vue file.
export function scriptSymbols(file, text) {
  const symbols = []
  let comment = []
  for (const raw of text.split('\n')) {
    const line = raw.trimEnd()
    if (/^\s*\/\/ ?/u.test(line)) {
      comment.push(line.replace(/^\s*\/\/ ?/u, ''))
      continue
    }
    const said = brief(comment, 130)
    comment = []
    let found
    if ((found = /^(?:export\s+)?(?:async\s+)?function\s+(\w+)\s*(\([^)]*\))/u.exec(line))) {
      symbols.push({ kind: 'function', name: found[1], sig: `${found[1]}${found[2]}`, said, exported: line.startsWith('export') })
    } else if ((found = /^export\s+(?:const|let|class)\s+(\w+)/u.exec(line))) {
      symbols.push({ kind: 'export', name: found[1], sig: found[1], said, exported: true })
    } else if ((found = /^test\('((?:[^'\\]|\\.)*)'/u.exec(line))) {
      symbols.push({ kind: 'test', name: found[1] })
    } else if (file.endsWith('.vue') && (found = /^\s{2}props:\s*(\{.*\}),?$/u.exec(line))) {
      symbols.push({ kind: 'props', name: 'props', sig: found[1], said: '' })
    }
  }
  return symbols
}
