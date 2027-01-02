// The text rules check.mjs applies to C++ source: direct storage reads that need an "access:" comment,
// and memory held by hand. Kept apart so the tools' own tests can call them on small texts.
import { SHOWN, SHOWN_LIST, shownNames } from './shown.mjs'

// Every virtual method of IStore that reads stored data, as src/storage/Store.h declares it.
export const STORE_READ_METHODS = ['Read', 'Search', 'SearchRead', 'Count', 'Group', 'RelRead', 'Children', 'LoadApps', 'LoadAppBuilds', 'LockUnchanged', 'KeptSecret', 'LoadFieldNotes', 'CountLinks', 'IsLinkedByNobody', 'LoadWrongPasswords', 'ClassesTries']

// The other virtual methods of IStore: transactions, schema changes, writes, and the connection's own state or identity.
export const STORE_OTHER_METHODS = [
  'Connect', 'Begin', 'Commit', 'Rollback', 'Savepoint', 'RollbackTo', 'Release', 'LimitTime', 'LimitLockWait', 'KnowsUnicodeCapitals', 'Alive', 'Reusable',
  'EnsureTable', 'MovesWaiting', 'ForgetKinds', 'DeleteStored', 'NoteMovesDone', 'NamesOfColumn', 'EnsureReference', 'DropReference', 'NewId', 'Insert', 'InsertAt', 'Update', 'UpdateRows',
  'Remove', 'BeginBatch', 'EndBatch', 'EnsureIndex', 'EnsureConstraints', 'EnsureRelation', 'RelAdd', 'RelRemove', 'LockRow', 'LockRows', 'RenewStamps',
  'Increment', 'AddTo', 'LockKey', 'TakeKeyIfFree', 'KeyHolder', 'LiftTimeLimits', 'TakeFromCounter', 'CounterTaken', 'LockCounter', 'ForgetCounter', 'EnsureWatched', 'ChangesNoted', 'ChangesNotedNow', 'BeginBeside', 'BeginWithClassesAlone', 'ClassesNumber', 'ClassesNumberNow', 'NewClassesNumber', 'Fingerprint', 'RunningSince', 'ClockMicros', 'SaveApps', 'BytesOnDisk', 'KeepAppBuild', 'ColumnSorts', 'ChangeColumn', 'KeepFieldNotes',
  'JoinServers', 'BeatAsServer', 'HoldFirstPlace', 'RemoveSilentServers', 'LeaveServers', 'CountWrongPasswords', 'ForgetWrongPasswords', 'HoldWrongPasswords', 'NoteAttempts', 'EndAttempt', 'NoteClassesTry',
]

// The virtual methods `header` declares, in order; the destructor is left out.
export function storeMethods(header) {
  return header
    .split('\n')
    .filter((line) => /^\s*virtual\s/u.test(line))
    .map((line) => /([~A-Za-z_]\w*)\s*\(/u.exec(line)?.[1])
    .filter((name) => name && name !== '~IStore')
}

// What the lists above miss or still hold: a virtual of IStore put in neither list, or a name Store.h no longer declares.
export function storeMethodProblems(header) {
  const declared = storeMethods(header)
  const listed = [...STORE_READ_METHODS, ...STORE_OTHER_METHODS]
  return [
    ...declared
      .filter((name) => !listed.includes(name))
      .map((name) => `src/storage/Store.h: IStore::${name} is new: put it in STORE_READ_METHODS or STORE_OTHER_METHODS in tools/rules.mjs`),
    ...listed
      .filter((name) => !declared.includes(name))
      .map((name) => `tools/rules.mjs lists IStore::${name}, which no longer exists in src/storage/Store.h`),
  ]
}

// The read methods of IStore that `header` declares.
export function storeReadMethods(header) {
  const declared = storeMethods(header)
  return STORE_READ_METHODS.filter((name) => declared.includes(name))
}

// The same text with comments and string or character literals blanked out; line breaks stay, so line numbers do.
function codeWithoutCommentsOrTexts(text) {
  return text.replace(/R"([^\s()\\]{0,16})\([\s\S]*?\)\1"|\/\*[\s\S]*?\*\/|\/\/[^\n]*|"(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*'/gu, (found) => found.replace(/[^\n]/gu, ' '))
}

const saysAccess = (lines, at) => lines.slice(Math.max(0, at - 3), at + 1).some((near) => /\baccess: \S/u.test(near.slice(near.indexOf('//') === -1 ? near.length : near.indexOf('//'))))

// Where a file of the server works as the system (Sudo, FSystem) without an "access:" comment as below: a request is a user's, so
// each such place says why what it reads may be read, or what it gives of it (574).
export function unmarkedSystemWork(file, text) {
  const lines = text.split('\n')
  return codeWithoutCommentsOrTexts(text)
    .split('\n')
    .map((line, at) => (/(?:\.|->)Sudo\(\)|\bFSystem(?:Env)? \w+;|\bFAsSystem \w+\(/u.test(line) && !saysAccess(lines, at) ? `${file}:${at + 1} works as the system without an "// access:" comment saying why it may` : ''))
    .filter(Boolean)
}

// Whether a line reads JSON or XML with a library of others, whatever name that library's type goes by in its file (575).
export function readsOutsideText(line) {
  const reads = /\b\w+::(?:parse|accept|sax_parse|from_(?:cbor|msgpack|ubjson|bson|bjdata))\(|\.load_buffer\(|\.load_string\(|\.load_file\(|load_buffer_inplace\(|\bReadXml\((?!pugi::)/u
  return reads.test(line.replace(/\/\/.*$/u, ''))
}

// The direct storage reads in `text` without an "// access:" comment on their line or one of the three above.
export function unmarkedReads(file, text, readMethods = STORE_READ_METHODS) {
  const lines = text.split('\n')
  const calls = new RegExp(`\\b(Store|Schema|LiveSchema)(\\(\\))?(\\.|->)(?:${readMethods.join('|')})\\(`, 'u')
  const found = []
  lines.forEach((line, at) => {
    if (calls.test(line) && !saysAccess(lines, at)) {
      found.push(`${file}:${at + 1} reads storage directly without an "// access:" comment saying which check covers it`)
    }
  })
  return found
}

// The structs, classes and enums a file defines that every other file of the program sees too, each with its namespaces before
// it: none of a namespace without a name, of a function or of another type.
export function typesSeenByAll(text) {
  const code = codeWithoutCommentsOrTexts(text).replace(/^\s*#.*$/gmu, '')
  const found = []
  const open = [] // of each open bracket the namespace it opened; null for one without a name and for anything else
  let from = 0
  for (const mark of code.matchAll(/[{};]/gu)) {
    const said = code.slice(from, mark.index).trim()
    from = mark.index + 1
    if (mark[0] === '}') {
      open.pop()
    } else if (mark[0] === '{') {
      const space = /^(?:inline\s+)?namespace\s+([\w:]+)$/u.exec(said)
      const type = /^(?:template\s*<.*>\s*)?(?:struct|class|union|enum(?:\s+(?:class|struct))?)\s+(?:\[\[.*?\]\]\s*|alignas\([^)]*\)\s*)*([\w:]+)\s*(<[^{]*>)?\s*(?:final\b\s*)?(?::(?!:)[^{]*)?$/su.exec(said)
      if (type && !open.includes(null)) {
        found.push([...open, type[1] + (type[2] || '').replace(/\s/gu, '')].join('::'))
      }
      open.push(space ? space[1] : null)
    }
  }
  return found
}

// Types of one name in two files of one program, each `{ program, file, text }`. The linker keeps the functions of one of them for
// both, without a word: where they differ in size, what works with the other writes past it.
export function typesDefinedTwice(files) {
  const first = new Map()
  const problems = []
  for (const { program, file, text } of files) {
    for (const name of new Set(typesSeenByAll(text))) {
      const key = `${program} ${name}`
      if (first.has(key)) {
        problems.push(`${file} defines ${name}, as ${first.get(key)} does in the same program: give one another name, or put it in a namespace without a name`)
      } else {
        first.set(key, file)
      }
    }
  }
  return problems
}

// Where a whole structure may be taken as bytes: what copies or compares bytes; an address given as one of bytes; an address or a list
// beside its sizeof; and bits read as anything but a number. What stands in the unused bytes of a structure is anybody's: sent or saved it
// tells what the memory held before, and two alike compare as different.
// An address may take two steps to become one of bytes, through a variable of void*: that is castsOfKeptAddress, below.
// review: what this misses. It reads text, not types: a list of structures cast to bytes without a sizeof beside it, and an address that
// comes as void* out of a function or into one, or is kept as an address of its own type first. The memory rules of cl's analyzer and clang-tidy see the first of the two, and those only
// stop outside the few files cmake/warnings-shown.txt names.
const BYTE_KIND = String.raw`(?:const\s+)?(?:(?:un)?signed\s+char|char8_t|char|(?:std::)?byte|(?:std::)?uint8_t|BYTE|void)(?:\s+const)?\s*\*\s*(?:const\s*)?`
const AS_BYTES = new RegExp(
  [
    String.raw`\b(?:w?mem(?:cpy|cmp|move)|bcmp|(?:Rtl)?(?:Copy|Move|Equal)Memory|as_(?:writable_)?bytes|size_bytes|f(?:write|read)(?=\s*\(\s*&)|start_lifetime_as(?:_array)?)\s*(?:<[^;(]*>)?\(`,
    String.raw`\b(?:static|reinterpret)_cast<\s*(?!\s*void\s*\*\s*>)${BYTE_KIND}>\s*\(\s*(?:&|this\b|std::addressof\b)`, // void* alone is how a function's address is kept
    String.raw`\(\s*${BYTE_KIND}\)\s*(?:&|this\b)`,
    String.raw`(?:&\s*[A-Za-z_][\w.:]*(?:(?:->|\[)[\w.\]]*)*|\.data\(\)\s*\)?|\bthis)\s*,[^,;{}]*\bsizeof\b`,
    String.raw`\bbit_cast<(?!\s*(?:(?:std::)?u?int(?:8|16|32|64|ptr)_t|(?:std::)?(?:ptrdiff|size)_t|double|float)\s*>)`,
  ].join('|'),
  'gu',
)

// Where in `code` a variable of void* becomes an address of bytes after it was given an address that is known here: `&` something, this,
// another pointer, or where a list or a text begins, also with a cast around it. What a function gave as void* is memory without a type,
// and is let through. A variable of `auto` is one of void* when what it is given is cast to that.
const FROM_KEPT = new RegExp(String.raw`(?:\b(?:static|reinterpret)_cast<\s*(?!(?:const\s+)?void\b)${BYTE_KIND}>\s*\(|\(\s*(?!(?:const\s+)?void\b)${BYTE_KIND}\)\s*\(?)\s*([A-Za-z_]\w*)\s*[),;]`, 'gu')
const CAST_AROUND = /^(?:static|const|reinterpret)_cast<([^<>]*)>\s*\(([\s\S]*)\)$/u
const withoutCast = (given) => {
  const cast = CAST_AROUND.exec(given)
  return cast ? withoutCast(cast[2].trim()) : given
}
function castsOfKeptAddress(code) {
  return [...code.matchAll(FROM_KEPT)].filter((cast) => {
    const before = code.slice(0, cast.index)
    const made = [...before.matchAll(new RegExp(String.raw`\b(?:void\s*\*\s*(?:const\s+)?${cast[1]}\b|auto\s*\*?\s*(?:const\s+)?${cast[1]}\s*(?:=|\{)\s*(?:static|const|reinterpret)_cast<\s*(?:const\s+)?void\b)`, 'gu'))].at(-1)
    const given = made ? [...before.slice(made.index).matchAll(new RegExp(String.raw`\b${cast[1]}\s*(?:=(?!=)|\{)\s*([^;}]+)`, 'gu'))].map((found) => withoutCast(found[1].trim())) : []
    return given.some((from) => from !== 'nullptr' && (!from.endsWith(')') || /^(?:&|this\b|(?:std::)?addressof\b)|\.data\(\)$/u.test(from)))
  })
}

// The places in `text` where that is so with no comment "// bytes: <why it is right>" on its line or one of the three above.
export function wholeStructuresAsBytes(file, text) {
  const lines = text.split('\n')
  const code = codeWithoutCommentsOrTexts(text).replace(/^[ \t]*#[ \t]*include.*$/gmu, '')
  const at = [...new Set([...code.matchAll(AS_BYTES), ...castsOfKeptAddress(code)].map(({ index }) => code.slice(0, index).split('\n').length))]
  return at
    .filter((line) => !lines.slice(Math.max(0, line - 4), line).some((near) => /\/\/ bytes: \w/u.test(near)))
    .map((line) => `${file}:${line} takes memory as bytes: a structure has unused ones that hold anything. Use TextOver() (include/Strata/sdk/SdkMemory.h), field by field otherwise, or say "// bytes: <why it is right>"`)
}

// A new expression (default-initialised, an array, or placement new), delete, or malloc/calloc/realloc/free.
// The prefix leaves out names ending in "new", member access and operator new; delete leaves out "= delete".
const BY_HAND = /(^|[^\w.>:]|::)(?<!operator\s)new(?:\s*\([^;{}]*\))?\s+(?:::)?[A-Za-z_][\w:<>]*|(^|[^\w=])delete(\s*\[\])?\s+[A-Za-z_(*]|(^|[^\w.>])(malloc|calloc|realloc|free)\s*\(/u

// The hand-written memory in `text`: one problem for each line that holds it.
export function handWrittenMemory(file, text) {
  const found = []
  codeWithoutCommentsOrTexts(text)
    .split('\n')
    .forEach((line, at) => {
      if (BY_HAND.test(line)) {
        found.push(`${file}:${at + 1} holds memory by hand: use a smart pointer or a container, or name the file in tools/lists/own-memory.txt with why`)
      }
    })
  return found
}

// A type as the host counts it in a method's signature: without names, const and references, and one word for every kind of text.
function signatureType(type) {
  const bare = type.replace(/[=].*$/su, '').replace(/\bconst\b|\bStrata::|\bstd::|[&*]/gu, ' ')
  // Spaces within angle brackets go, so the first word is the whole type.
  const [first] = bare.replace(/<.*>/su, (inner) => inner.replace(/\s+/gu, '')).trim().split(/\s+/u)
  return { string: 'text', string_view: 'text' }[first] ?? first
}

// The arguments of a declaration, divided at the commas outside angle brackets and braces.
function argumentsOf(list) {
  const parts = ['']
  let depth = 0
  for (const letter of list.replace(/"(?:[^"\\]|\\.)*"/gu, '""')) {
    depth += '<{('.includes(letter) ? 1 : '>})'.includes(letter) ? -1 : 0
    if (letter === ',' && !depth) {
      parts.push('')
    } else {
      parts[parts.length - 1] += letter
    }
  }
  return parts.map((part) => part.trim()).filter(Boolean)
}

// Every method an app or the host declares under a name, as { file, line, name, signature }. What an extension
// takes to call the version before it (FSuper) is no part of the signature.
export function declaredMethods(file, text) {
  const found = []
  const add = (at, name, result, list) => found.push({ file, line: text.slice(0, at).split('\n').length, name, signature: `${signatureType(result)}(${argumentsOf(list).map(signatureType).filter((type) => type !== 'FSuper').join(', ')})` })
  for (const one of text.matchAll(/STRATA_METHOD\("(\w+)",\s*(\w+)\)/gu)) {
    const after = text.slice(one.index)
    const body = after.match(new RegExp(`\\n\\s*(?:\\[\\[nodiscard\\]\\]\\s*)?([\\w:<>]+)\\s+${one[2]}_Implementation\\(((?:[^()]|\\([^()]*\\))*)\\)`, 'u'))
    if (body) {
      add(one.index, one[1], body[1], body[2])
    }
  }
  for (const one of text.matchAll(/TMethod<([\w:]+)\(((?:[^()]|\([^()]*\))*)\)>\s+\w+\{"(\w+)"\}/gu)) {
    add(one.index, one[3], one[1], one[2])
  }
  return found
}

// A method's name means one signature in every model: an app that declares it with another is not mounted at all.
export function methodSignatureProblems(methods) {
  const first = new Map()
  const problems = []
  for (const method of methods) {
    const known = first.get(method.name)
    if (!known) {
      first.set(method.name, method)
    } else if (known.signature !== method.signature) {
      problems.push(`${method.file}:${method.line} declares '${method.name}' as ${method.signature}, but ${known.file}:${known.line} as ${known.signature}: the app would not be mounted; give one of them a name of its own`)
    }
  }
  return problems
}

// The model classes of one app's sources ({ file, text }) that its STRATA_APP never registers: their models and fields are
// written and compiled, but no database has them.
export function unregisteredModels(sources) {
  const registered = new Set(sources.flatMap(({ text }) => [...text.matchAll(/\bRegister<([^>;]+)>\(/gu)]).flatMap(([, names]) => names.split(',').map((name) => name.trim())))
  return sources.flatMap(({ file, text }) =>
    text.split('\n').flatMap((line, at) => {
      const name = /^\s*STRATA_MODEL_CLASS\((\w+)\)/u.exec(line)?.[1]
      return name && !registered.has(name) ? [`${file}:${at + 1} declares ${name}, which the app never registers: its fields and methods are not there`] : []
    }),
  )
}

// What `text` switches off of the compilers' and the analyzers' warnings, or lets be said without stopping the build, each as { line, what }.
export function warningsSwitchedOff(text) {
  const found = []
  text.split('\n').forEach((line, at) => {
    const code = line.replace(/^\s*#(?!\s*pragma)[^\n]*$/u, '') // a comment of cmake or a script
    const add = (what) => found.push({ line: at + 1, what })
    for (const [what] of code.matchAll(/(?<![\w/])\/wd(\d{4,5}|\$\{\w+\})|(?<![\w-])-Wno-(?:error=)?(?:\$\{\w+\}|[\w+-]+)|(?<=["'])[/-]w(?=["'])|(?<=["'\s;(])\/W[0-3](?=["'\s;)]|$)|(?<=["'\s;,(])[/-](?:WX-|w[1-4o]\d{4,5}\b|external:anglebrackets\b)/gu)) {
      add(what)
    }
    for (const [what] of code.matchAll(/STRATA_WARNINGS_AS_ERRORS\b[^\w\n]{1,4}(?:OFF|0|NO?|FALSE)\b/giu)) { // nothing stops that build at all
      add(what)
    }
    for (const [what] of code.matchAll(/^(?:Checks|WarningsAsErrors):(?!\s*'\*'\s*$).*$/gu)) { // .clang-tidy: every check, each stopping
      add(what)
    }
    for (const [, kind, numbers] of code.matchAll(/pragma\s+warning\s*\(\s*(\w+)?[^)]*?:\s*([\d\s]+)/gu)) { // default lowers what stops the build to what is said
      if (kind !== 'error') {
        numbers.trim().split(/\s+/u).forEach((number) => add(kind === 'default' ? `default ${number}` : number))
      }
    }
    for (const [what] of code.matchAll(/pragma\s+warning\s*\(\s*push\s*,\s*\d/gu)) { // a level for all that follows
      add(what)
    }
    for (const [, what] of code.matchAll(/diagnostic\s+(?:ignored|warning)\s+"([^"]+)"/gu)) {
      add(what)
    }
    // Code taken for a library of the system, of which nothing is said: only what is in third_party may be.
    for (const [what] of code.matchAll(/\bsystem_header\b|(?<![\w-])-isystem\b|\bCMAKE_PCH_PROLOGUE\s+(?!"")[^\s)]+/gu)) {
      add(what)
    }
    for (const [, places] of code.matchAll(/include_directories\([^)]*?\bSYSTEM\b([^)]*)/gu)) {
      places.trim().split(/\s+/u).filter((place) => !/^(?:PRIVATE|PUBLIC|INTERFACE|BEFORE|AFTER)$|\bthird_party\b/u.test(place)).forEach((place) => add(`SYSTEM ${place}`))
    }
    for (const [, what] of code.matchAll(/\b(NOLINT(?:NEXTLINE|BEGIN)?(?:\([^)]*\))?)/gu)) {
      add(what.replace(/NEXTLINE|BEGIN/u, ''))
    }
  })
  return found
}

// The two spellings of the build itself, and nowhere else: what cmake/warnings-shown.txt names, one after the other, and the copies
// broken on purpose, which are thrown away.
const BUILDS_OWN = { 'cmake/StrataWarnings.cmake': `-Wno-error=\${name}`, 'tools/noticed.mjs': 'STRATA_WARNINGS_AS_ERRORS=OFF' }

// The places in `text` that end the program where they stand. What it works with (the database, the files, the threads) ends with
// Host::FProgramRun, an object of main(): nothing of that happens when something else ends the program. One that must stay says why
// in a comment "// ends:" on its line or one of the three above.
export function programEndings(file, text) {
  const lines = text.split('\n')
  return codeWithoutCommentsOrTexts(text)
    .split('\n')
    .flatMap((line, at) => {
      const [, ending] = line.match(/(?:^|[^\w.>])((?:std::|::)?(?:exit|quick_exit|_exit|_Exit|ExitProcess|terminate|abort|__fastfail|TerminateProcess\s*\(\s*GetCurrentProcess))\s*\(/u) || []
      return ending && !lines.slice(Math.max(0, at - 3), at + 1).some((near) => /\/\/ ends:/u.test(near)) ? [`${file}:${at + 1} ends the program with ${ending}: throw, or give the number back to main(), so that what the program works with is ended`] : []
    })
}

// The files of tests that the build puts in no list (CMakeLists.txt, STRATA_TEST_SOURCES), so that their tests never run: `build`
// is the text of that CMakeLists.txt. A listed file has an area of the name the list gives it, or the program is not linked.
export function unlistedTestProblems(build, texts) {
  const subjects = build.match(/^foreach\(subject (worlds [a-z ]+)\)$/mu)[1].split(' ')
  return texts
    .filter(({ file, text }) => /^tests\/.*\.(?:cpp|h)$/u.test(file) && /^(?:\t*Run\(|\s*(?:static |constinit |const |inline )*FArea \w+\()/mu.test(text))
    .filter(({ file }) => {
      const [, subject] = file.match(/^tests\/([a-z]+)\/[A-Za-z]+Tests\.cpp$/u) || []
      return !subjects.includes(subject)
    })
    .map(({ file }) => `${file} has tests, and the build lists none of them: put them in tests/<${subjects.join('|')}>/<Subject>Tests.cpp`)
}

// Names that stand for many warnings, and so for some nobody agreed to.
const GROUPS = new Set(['all', 'extra', 'everything', 'pedantic', 'most', 'error', 'default', 'system-headers', 'clang-diagnostic-error', 'clang-diagnostic-everything'])
const SPELLED = { cl: /^\d{4,5}$/u, clang: /^[a-z][a-z0-9+-]*$/u, gcc: /^[a-z][a-z0-9+-]*(?:=[a-z]+)?$/u, 'clang-tidy': /^[a-zA-Z][a-zA-Z0-9+.-]*-[a-zA-Z0-9+.-]*$/u }

// The one place where gcc's effc++ is only shown: && and || of FDomain, whole and with nothing beside them.
const DOMAIN_SIGNS = `
#if defined(__GNUC__) && !defined(__clang__)
#\tpragma GCC diagnostic push
#\tpragma GCC diagnostic warning "-Weffc++"
#endif
friend FDomain operator&&(const FDomain& Left, const FDomain& Right)
{
return All({Left, Right});
}
friend FDomain operator||(const FDomain& Left, const FDomain& Right)
{
return Any({Left, Right});
}
#if defined(__GNUC__) && !defined(__clang__)
#\tpragma GCC diagnostic pop
#endif
`

// Round an #include of outside code whose places gcc makes into ours: that code alone, and nothing beside it.
const FOR_GCC = '#if defined(__GNUC__) && !defined(__clang__)\n'
const PUSH = '#\tpragma GCC diagnostic push\n'
const POP = '#\tpragma GCC diagnostic pop\n#endif\n'
const SUMS = `#\tpragma GCC diagnostic warning "-Wstrict-overflow"
#\tpragma GCC diagnostic warning "-Wstrict-overflow=5" // as much is asked as everywhere: the line above alone would ask less from here on
`

// The places between gcc's pragmas, each by the letter and once in its file: the names lowered there and, for outside code, the files gcc
// names when it says one.
const BY_THE_LETTER = {
  domain_signs: { text: DOMAIN_SIGNS, says: ['-Weffc++'] },
  json_library: { text: `\n${FOR_GCC}${PUSH}${SUMS}#endif\n#include <nlohmann/json.hpp>\n${FOR_GCC}${POP}`, says: ['-Wstrict-overflow', '-Wstrict-overflow=5'], reported: ['third_party/nlohmann/json.hpp'] },
  standard_sort: { text: `\n${FOR_GCC}${PUSH}${SUMS}#\tinclude <bits/stl_heap.h>\n${POP}`, says: ['-Wstrict-overflow', '-Wstrict-overflow=5'], reported: ['bits/stl_heap.h'] },
  standard_patterns: { text: `\n${FOR_GCC}${PUSH}#\tpragma GCC diagnostic warning "-Walloc-zero"\n#endif\n#include <regex> // IWYU pragma: export\n${FOR_GCC}${POP}`, says: ['-Walloc-zero'], reported: ['bits/regex_executor.h'] },
}

// What is wrong in the list of warnings that are only shown (cmake/warnings-shown.txt): a line without a day or words, a name that is a
// pattern or stands for many, a place it does not describe, or a place that holds more than other people's code.
export function shownListProblems(text) {
  const { places, files, names } = shownNames(text)
  const wrong = (at, why) => `${SHOWN_LIST}:${at} ${why}`
  const seen = new Set()
  const problems = names.flatMap(({ at, place, compiler, name, day, words }) => {
    const known = `${place} ${compiler} ${name}`
    const twice = seen.has(known)
    seen.add(known)
    return [
      ...(place === 'everywhere' || places[place] || files[place] ? [] : [wrong(at, `names no place there is: ${place}`)]),
      ...(!SPELLED[compiler]?.test(name ?? '') || GROUPS.has(name) ? [wrong(at, `names no single warning of a compiler: ${compiler} ${name}`)] : []),
      ...(/^\d{4}-\d\d-\d\d$/u.test(day ?? '') && words ? [] : [wrong(at, `does not say on which day the owner agreed to ${name}, and what it says`)]),
      ...(twice ? [wrong(at, `stands there twice: ${known}`)] : []),
    ]
  })
  const kept = /^third_party\/\w+\/$/u
  const single = /^(?:src|include|apps|tests)\/[\w/.]+\.(?:cpp|h)$/u
  problems.push(...Object.entries(files).flatMap(([place, held]) => held.filter((one) => !single.test(one) && !BY_THE_LETTER[place]?.reported?.includes(one)).map((one) => `${SHOWN_LIST}: ${place} holds ${one}, which is no single file of ours`)))
  return [...problems, ...Object.entries(places).flatMap(([place, held]) => held.filter((one) => !kept.test(one)).map((one) => `${SHOWN_LIST}: the place ${place} holds ${one}, which is code that can be mended`))]
}

// Whether the lines of a file that lower a warning stand between a push and its pop, with nothing included there: what another file has is
// then not lowered with it.
export function lowersOnlyItsOwn(text) {
  let within = false
  let own = true
  for (const line of text.split('\n')) {
    const [, pragma] = /^\s*#\s*pragma\s+warning\s*\(\s*(push|pop|default)\b/u.exec(line) ?? []
    own &&= !(pragma === 'push' && within) && !(pragma !== 'push' && pragma && !within) && !(within && /^\s*#\s*include\b/u.test(line))
    within = pragma === 'push' || (within && pragma !== 'pop')
  }
  return own && !within
}

// Says yes so many times, and no from then on.
const atMost = (times) => {
  let left = times
  return () => {
    left -= 1
    return left >= 0
  }
}

// The parts a check says it left out because this computer lacks something it could have: a compiler, a database, a build. Not what no
// such computer can do yet ("so far"), nor single tests, which say themselves what they lack ("skipped for want of").
export function partsLeftOut(note) {
  return note.split('; ').filter((part) => /(?:^|: )skipped(?::| \()/u.test(part) && !part.endsWith('so far'))
}

// Every place where a warning is switched off, turned down or shown without stopping the build, but for what the list has.
export function silencedWarningProblems(texts, { files, names } = SHOWN) {
  return texts.flatMap(({ file, text }) => {
    const lowered = names.filter((one) => one.compiler === 'cl' && files[one.place]?.includes(file) && lowersOnlyItsOwn(text)).map((one) => `default ${one.name}`)
    const bare = text.replace(/^[ \t]+/gmu, '')
    const around = Object.entries(BY_THE_LETTER).filter(([place, one]) => files[place]?.includes(file) && bare.split(one.text).length > 1).flatMap(([, one]) => one.says)
    const isShown = (what) => around.includes(what) && Boolean(around.splice(around.indexOf(what), 1))
    const isOwn = atMost(1) // the build says it once: a second time would be another list
    return warningsSwitchedOff(text)
      .filter(({ what }) => !(what === BUILDS_OWN[file] && isOwn()) && !isShown(what) && !lowered.includes(what))
      .filter(({ what }) => !/^[/-]w$/u.test(what) || /cmake/iu.test(file)) // -w of a program that is no compiler: pg_ctl waits with it
      .map(({ line, what }) => `${file}:${line} switches a warning off (${what}): mend what it says; only the owner may let one be, in writing`)
  })
}

// The standard library's sorts that move things about in a heap: gcc says a sum of each (strict-overflow), and as it says so without stopping
// for the sake of outside code (standard_sort in the list), ours have none. stable_sort does the same and is told nothing.
export function heapSorts(file, text) {
  const byCompiler = 'include/Strata/sdk/SdkFixed.h' // sorts while the program is built: nothing of it is in the program
  return codeWithoutCommentsOrTexts(text).split('\n').flatMap((line, at) => {
    const [, sort] = /\b(?:std|ranges)::((?:partial_)?sort(?:_copy|_heap)?|nth_element|(?:make|push|pop)_heap|priority_queue)\b/u.exec(line) ?? []
    return sort && !(file === byCompiler && line.trim() === 'std::ranges::sort(Out, {}, Key);') ? [`${file}:${at + 1} sorts with ${sort}: use stable_sort, of which gcc says nothing`] : []
  })
}

// Where the `mark` first stands outside every bracket, from `start` on; -1 when it does nowhere. The two colons of a name are no mark.
function placeOutside(text, mark, start = 0) {
  let depth = 0
  for (let at = start; at < text.length; at += 1) {
    if ('([{'.includes(text[at])) {
      depth += 1
    } else if (')]}'.includes(text[at])) {
      depth -= 1
    } else if (text.startsWith('::', at)) {
      at += 1
    } else if (depth === 0 && text[at] === mark) {
      return at
    }
  }
  return -1
}

// A choice between a list a function gives and a view of one (`c ? IdsIn(x) : Detail::ListOf(&One, 1)`) is a view, and the list is gone before
// anything goes over it: memory that was let go of is read (1051). The compilers and analyzers say nothing of it.
export function viewsOfListsGone(file, text) {
  const isView = (part) => /^\s*(?:Strata::)?(?:Detail::(?:ListOf|IdsIn)\(|TListView<|std::span<)/u.test(part)
  return codeWithoutCommentsOrTexts(text).split('\n').flatMap((line, at) => {
    const [, over] = /^\s*for \([^:]*(?:::[^:]*)* : (.*)\)\s*\{?$/u.exec(line) ?? /\b(?:TListView|span)<[^=;]*> \w+ = (.*);$/u.exec(line) ?? []
    const asked = over ? placeOutside(over, '?') : -1
    const other = asked < 0 ? -1 : placeOutside(over, ':', asked + 1)
    return other >= 0 && isView(over.slice(asked + 1, other)) !== isView(over.slice(other + 1)) ? [`${file}:${at + 1} chooses between a list and a view of one: the list is gone before it is read. Give it a name first`] : []
  })
}

// A request's body is counted before it is read (840): ReadBody does both, in `bodyFile`, and is the one place that reads one.
// Whatever else the server reads as JSON says behind the line what it is.
export function uncountedReads(file, text, bodyFile = 'src/server/ServerInput.cpp') {
  const reads = text.split('\n').map((line, at) => ({ line, at })).filter(({ line }) => /\bRead(?:Outside)?Json\(/u.test(line.replace(/\/\/.*$/u, '')))
  const unsaid = reads.filter(({ line }) => !/\/\/ not a body: \S/u.test(line)).slice(file === bodyFile ? 1 : 0)
  return unsaid.map(({ at }) => `${file}:${at + 1} reads JSON from outside uncounted: a request's body through ReadBody (${bodyFile.replace('.cpp', '.h')}); anything else says behind the line what it is (// not a body: what)`)
}
