// What apps already built rely on, kept as it is: include/Strata/Abi.h is compared with the one of every
// interface in tests/released, and may only have been added to. What the other headers let an app say of itself since the last
// one kept (an option of a model class, a word of a builder, an attribute the host is sent, a macro) names its interface beside it.
//
//   node tools/interface.mjs            say what would break an app that is in use
//   node tools/interface.mjs --release  keep the interface as it is now: a folder in tests/released with today's
//                                       headers and the apps tests/fixtures/Kept.cpp and KeptFiles.cpp. Then build, run tools\test.ps1 -Accept
//                                       (it writes the folder's three texts) and go on with the next number
//
// Before the first release there is no such folder, and nothing an app could rely on.
//
// What may be added: a function at the end of st_host_api, a field at the end of st_app_info, a value to an
// enum, a new type. Everything else is laid out inside apps and stays. An addition needs the next number.
import { execFileSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { gunzipSync, gzipSync } from 'node:zlib'

const root = join(dirname(fileURLToPath(import.meta.url)), '..')
// The structs that may grow at their end: apps reach both through a pointer, and both say their size.
const growing = new Set(['st_host_api', 'st_app_info'])

function squeeze(text) {
  return text.replace(/\s+/gu, ' ').trim()
}

// The pieces of `code` between the separators that stand in no bracket; a function's body ends its piece as well.
function topLevel(code, separator, functions = false) {
  const pieces = []
  let depth = 0
  let piece = ''
  for (const letter of code) {
    depth += '{('.includes(letter) ? 1 : '})'.includes(letter) ? -1 : 0
    const ends = depth === 0 && (letter === separator || (functions && letter === '}' && /^static inline/u.test(piece.trim())))
    piece += letter === separator && depth === 0 ? '' : letter
    if (ends) {
      pieces.push(piece)
      piece = ''
    }
  }
  return [...pieces, piece].map(squeeze).filter(Boolean)
}

// An enum's values, each with the number it has: one put in between would change those after it.
function numbered(parts) {
  let next = 0
  return parts.map((part) => {
    const [name, value] = part.split('=').map((half) => half.trim())
    next = value === undefined ? next : Number(value)
    next += 1
    return `${name} = ${next - 1}`
  })
}

// The declarations of an Abi.h: {name: {kind, parts}}, where the parts of a struct or an enum are its members.
export function declarationsOf(text) {
  const plain = text
    .replace(/\/\*[\s\S]*?\*\//gu, ' ')
    .replace(/\/\/.*$/gmu, ' ')
    .replace(/\\\r?\n/gu, ' ')
  const found = {}
  // Switches of the compiler and the numbers of the interface itself are not what an app is laid out by.
  for (const [, name, value] of plain.matchAll(/^[ \t]*#[ \t]*define[ \t]+(\w+(?:\([^)]*\))?)[ \t]*(.*)$/gmu)) {
    if (!/^STRATA_(ABI_VERSION|ABI_OLDEST|ABI_H)$/u.test(name)) {
      found[`#define ${name}`] = { kind: 'define', parts: [...(found[`#define ${name}`]?.parts || []), squeeze(value)] }
    }
  }
  let code = squeeze(plain.replace(/^[ \t]*#.*$/gmu, ' '))
  code = code.replace(/^extern "C" \{/u, '').replace(/\}\s*$/u, '')
  for (const declaration of topLevel(code, ';', true)) {
    const body = /^(?:typedef )?(struct|enum|union) (\w+)(?: STRATA_FLAGS)? \{(.*)\}(?: \w+)?$/u.exec(declaration)
    if (body) {
      const parts = topLevel(body[3], body[1] === 'enum' ? ',' : ';')
      found[body[2]] = { kind: body[1], parts: body[1] === 'enum' ? numbered(parts) : parts }
    } else {
      found[declaration] = { kind: 'line', parts: [declaration] }
    }
  }
  return found
}

// What an app built with the interface `before` would not find in `now`, a sentence each.
export function brokenBetween(before, now) {
  const problems = []
  for (const [name, was] of Object.entries(before)) {
    const is = now[name]
    if (!is) {
      problems.push(`${name} is gone, or no longer what it was`)
    } else if (is.kind === 'enum') {
      problems.push(...was.parts.filter((part) => !is.parts.includes(part)).map((part) => `${name}: "${part}" is no longer so`))
    } else {
      const at = was.parts.findIndex((part, index) => is.parts[index] !== part)
      if (at >= 0) {
        problems.push(`${name}: "${was.parts[at]}" is now ${is.parts[at] ? `"${is.parts[at]}"` : 'gone'}`)
      } else if (is.parts.length > was.parts.length && !growing.has(name)) {
        problems.push(`${name}: "${is.parts[was.parts.length]}" was added, and apps in use have laid it out without`)
      }
    }
  }
  return problems
}

// Whether there is something in `now` that `before` had not.
function isMore(before, now) {
  return Object.entries(now).some(([name, is]) => !before[name] || is.parts.length > before[name].parts.length)
}

// The words an app declares itself with, each with how it stands in a header.
const declaring = {
  'the class option': /\bModelType::(_[a-z]\w*)/gu,
  'the builder\'s word': /\bF(?:\w+&|FieldSpec) ([A-Z]\w*)\(/gu,
  'the attribute': /\bAttr\("(\w+)"/gu,
  'the macro': /^[ \t]*#[ \t]*define[ \t]+(STRATA_[A-Z]\w*)/gmu,
}

// Those words in the header text `text`: {"the class option _order": the numbers of the lines that say it}, from 0.
export function declarersIn(text) {
  const found = {}
  text.split(/\r?\n/u).forEach((line, at) => {
    const code = line.replace(/\/\/.*$/u, '')
    Object.entries(declaring).forEach(([kind, wanted]) => [...code.matchAll(wanted)].forEach(([, name]) => {
      (found[`${kind} ${name}`] ||= []).push(at)
    }))
  })
  return found
}

// What the headers `now` let an app say that those `before`, kept as interface `kept`, did not, and what is wrong with how it is
// said there. An app built with the older headers has to notice: they pass over a class option they do not know, in silence, so a
// new one has a type of its own, which they lack, and a check that it is given that type.
export function unnumbered(before, now, kept, version) {
  const known = declarersIn(before)
  const lines = now.split(/\r?\n/u)
  // On its line; of an attribute, also on that of the word that sends it, just above.
  const says = (what, at) => lines.slice(Math.max(0, at - (what.startsWith('the attribute') ? 2 : 0)), at + 1).some((line) => {
    const since = Number(/\/\/ since (\d+)\b/u.exec(line)?.[1])
    return since > kept && since <= version
  })
  const typed = (option) => {
    const type = new RegExp(`static_assert\\(std::is_same_v<decltype\\(ModelType::${option}\\), const (\\w+)>`, 'u').exec(now)?.[1]
    return Boolean(type) && !new RegExp(`\\b${type}\\b`, 'u').test(before)
  }
  return Object.entries(declarersIn(now)).filter(([what]) => !known[what]).flatMap(([what, places]) => {
    if (version === kept) {
      return [`${what} is not of interface ${kept} as it was released: STRATA_ABI_VERSION has to be ${kept + 1}`]
    }
    const option = /^the class option (\w+)$/u.exec(what)?.[1]
    return [
      ...(places.some((at) => says(what, at)) ? [] : [`${what} is newer than interface ${kept} and does not say so: "// since ${version}" goes beside it`]),
      ...(option && !typed(option) ? [`${what} is passed over in silence by the headers of interface ${kept}: give it a type of its own that they lack, and a static_assert of that type`] : []),
    ]
  })
}

const numberOf = (text, name) => Number(new RegExp(`#define ${name} (\\d+)[uU]`, 'u').exec(text)?.[1])

// The names of accounts a tar.gz archive holds beside its files: none in one of packed().
export function ownersIn(archive) {
  const bytes = gunzipSync(archive)
  const found = new Set()
  for (let at = 0; at + 512 <= bytes.length && bytes[at];) {
    const text = (from, length) => bytes.toString('latin1', at + from, at + from + length).replace(/\0.*$/su, '')
    found.add(text(265, 32)).add(text(297, 32))
    at += 512 * (1 + Math.ceil(parseInt(text(124, 12), 8) / 512))
  }
  return [...found].filter(Boolean)
}

const releasedIn = (source) => join(source, 'tests', 'released')

// What an app is built with, {the path it includes it by: its bytes}, in the Strata sources at `source`.
export function headersOf(source) {
  const headers = readdirSync(join(source, 'include/Strata'), { recursive: true }).map((name) => name.replaceAll('\\', '/')).filter((name) => name.endsWith('.h') && !['Host.h', 'Server.h'].includes(name))
  const models = readdirSync(join(source, 'apps/base/models')).filter((name) => name.endsWith('.h')) // <base/models/...>, which BaseModels.h includes
  return Object.fromEntries([...headers.map((name) => [`Strata/${name}`, 'include']), ...models.map((name) => [`base/models/${name}`, 'apps'])].map(([name, under]) => [name, readFileSync(join(source, under, name))]))
}

// Everything that is wrong with the interface in the Strata sources at `source`, a sentence each.
export function interfaceProblems(source = root) {
  const released = releasedIn(source)
  const text = readFileSync(join(source, 'include/Strata/Abi.h'), 'utf8')
  const now = declarationsOf(text)
  const version = numberOf(text, 'STRATA_ABI_VERSION')
  const oldest = numberOf(text, 'STRATA_ABI_OLDEST')
  const kept = existsSync(released) ? readdirSync(released).map(Number).sort((left, right) => left - right) : []
  const problems = []
  for (let number = oldest; number < version; number += 1) {
    if (!kept.includes(number)) {
      problems.push(`tests/released/${number} is missing, and interface ${number} is still taken`)
    }
  }
  for (const number of kept) {
    if (number < oldest || number > version) {
      problems.push(`tests/released/${number} is there, and the interfaces taken are ${oldest} to ${version}`)
      continue
    }
    const owners = ownersIn(readFileSync(join(released, String(number), 'headers.tar.gz')))
    if (owners.length) {
      problems.push(`tests/released/${number}/headers.tar.gz names the account that packed it (${owners.join(', ')}): pack it with packed()`)
    }
    // tar runs inside the folder: no path of this computer is handed to it.
    const before = declarationsOf(execFileSync('tar', ['-xzOf', 'headers.tar.gz', 'Strata/Abi.h'], { cwd: join(released, String(number)), encoding: 'utf8' }))
    problems.push(...brokenBetween(before, now).map((problem) => `include/Strata/Abi.h breaks the apps built for interface ${number}: ${problem}`))
    if (number === version && isMore(before, now)) {
      problems.push(`include/Strata/Abi.h has more than interface ${number} had when it was released: STRATA_ABI_VERSION has to be ${number + 1}`)
    }
  }
  const last = kept.filter((number) => number <= version).at(-1)
  if (last !== undefined) {
    const before = execFileSync('tar', ['-xzOf', 'headers.tar.gz'], { cwd: join(released, String(last)), encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 })
    problems.push(...unnumbered(before, Object.values(headersOf(source)).join('\n'), last, version).map((problem) => `include/Strata: ${problem}`))
  }
  return problems
}

// Files as a tar.gz archive, {name: bytes}: the same bytes whoever packs them and when. It is written here because tar
// puts the account name of whoever runs it beside every file, and these archives are public.
export function packed(files) {
  const blocks = Object.entries(files).flatMap(([name, bytes]) => {
    const head = Buffer.alloc(512)
    if (Buffer.byteLength(name) > 100) {
      throw new Error(`${name} is longer than the 100 bytes a tar archive has for it`)
    }
    // Where each part of the header stands: name, mode, owner, group, size, time, the sum of the header, a file, the kind of archive.
    for (const [at, text] of [[0, name], [100, '0000644\0'], [108, '0000000\0'], [116, '0000000\0'], [124, `${bytes.length.toString(8).padStart(11, '0')}\0`], [136, '00000000000\0'], [148, ' '.repeat(8)], [156, '0'], [257, 'ustar\x0000']]) {
      head.write(text, at, 'latin1')
    }
    head.write(`${head.reduce((sum, byte) => sum + byte, 0).toString(8).padStart(6, '0')}\0 `, 148, 'latin1')
    return [head, bytes, Buffer.alloc((512 - (bytes.length % 512)) % 512)]
  })
  return gzipSync(Buffer.concat([...blocks, Buffer.alloc(1024)]), { level: 9 })
}

// Keeps the interface of the Strata sources at `source` and gives its number.
export function release(source = root) {
  const version = numberOf(readFileSync(join(source, 'include/Strata/Abi.h'), 'utf8'), 'STRATA_ABI_VERSION')
  const folder = join(releasedIn(source), String(version))
  if (existsSync(folder)) {
    throw new Error(`interface ${version} is released already; what came since needs the next number`)
  }
  const headers = packed(headersOf(source))
  mkdirSync(folder, { recursive: true })
  cpSync(join(source, 'tests/fixtures/Kept.cpp'), join(folder, 'App.cpp'))
  cpSync(join(source, 'tests/fixtures/KeptFiles.cpp'), join(folder, 'Files.cpp'))
  writeFileSync(join(folder, 'headers.tar.gz'), headers)
  return version
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  if (process.argv.includes('--release')) {
    console.log(`tests/released/${release()} is made: build, and run tools\\test.ps1 -Accept`)
  } else {
    const problems = interfaceProblems()
    problems.forEach((problem) => console.log(problem))
    console.log(problems.length ? `interface: ${problems.length} broken` : 'interface: apps in use go on as they are')
    process.exitCode = problems.length ? 1 : 0
  }
}
