// Finds what nothing uses: functions, types and keys of the host, the SDK and the apps that are only declared,
// exports of the client nobody imports, and style classes no screen names. check.mjs runs it as "unused".
import { cppSymbols, isCpp, projectFiles, read, renamedCode, scriptSymbols } from './lib.mjs'

// How often each word is in the C++ of these files, outside texts and comments.
function wordsIn(files) {
  const words = new Map()
  for (const file of files) {
    renamedCode(read(file), { get: (word) => void words.set(word, (words.get(word) || 0) + 1) })
  }
  return words
}

// How many lines declare or define a function, by its name.
function declarations(files) {
  const count = new Map()
  const first = /^\t*(?:template\s*<.*>\s+)?(?:(?:static|inline|virtual|explicit|constexpr|friend|extern|\[\[\w+\]\]|STRATA_\w+)\s+)*[\w:]+(?:<.*>)?[\s*&]+(?:STRATA_CALL\s+)?(?:\w+::)*(\w+)\(/u
  for (const line of files.flatMap((file) => read(file).split('\n'))) {
    const found = /^\s*(\/\/|(return|else|throw|delete|new|case)\b)/u.test(line) ? null : first.exec(line)
    if (found && !line.split('(')[0].includes('=')) {
      count.set(found[1], (count.get(found[1]) || 0) + 1)
    }
  }
  return count
}

// C++ that nobody calls, tests and benchmarks counted as callers. What only the mechanism names (a method's
// _Implementation, operators, the types of the C interface) is left out.
export function unusedCpp() {
  const files = projectFiles().filter(isCpp)
  const product = files.filter((file) => /^(src|include|apps)\//u.test(file))
  const words = wordsIn(files)
  const declared = declarations(product)
  const kinds = ['function', 'type', 'macro', 'field key', 'method key']
  return product.flatMap((file) =>
    cppSymbols(read(file))
      .filter((one) => kinds.includes(one.kind) && !/_Implementation$|^operator|^st_|^~/u.test(one.name))
      .filter((one) => (words.get(one.name) || 0) <= (one.kind === 'function' ? Math.max(1, declared.get(one.name) || 1) : 1))
      .map((one) => `${file}: nothing uses ${one.name}`),
  )
}

// Whether a file names a namespace for its texts and has no text. clang refuses that in a .cpp file.
export function emptyTextNamespace(text) {
  const code = text.replace(/^\s*\/\/.*$/gmu, '')
  return /^#define LOCTEXT_NAMESPACE\b/mu.test(code) && !/\bLOCTEXT\s*\(/u.test(code)
}

// The C++ files of which that is so.
export function unusedNamespaces() {
  return projectFiles()
    .filter((file) => isCpp(file) && emptyTextNamespace(read(file)))
    .map((file) => `${file}: LOCTEXT_NAMESPACE is defined and the file has no LOCTEXT`)
}

// Exports of the client that only their own file's line names, and classes of the style sheet that no file writes.
// A class put together from parts ("tint-" + number), or made by a transition ("drop-enter-active"), counts as named by its first part.
export function unusedInClient() {
  const scripts = projectFiles().filter((file) => /^client\/.*\.(js|vue|mjs)$/u.test(file))
  const texts = scripts.map((file) => read(file).replace(/^\s*(\/\/|\*).*$/gmu, ''))
  const named = (name) => texts.reduce((sum, text) => sum + (text.match(new RegExp(`\\b${name}\\b`, 'gu')) || []).length, 0)
  const said = scripts
    .filter((file) => file.startsWith('client/src/'))
    .flatMap((file) => scriptSymbols(file, read(file)).filter((one) => /^\w+$/u.test(one.name || '') && one.kind === 'export' && named(one.name) <= 1).map((one) => `${file}: nothing uses ${one.name}`))
  const everything = [...texts, ...projectFiles().filter((file) => isCpp(file) || /\.xml$/u.test(file)).map(read)].join('\n')
  const sheet = projectFiles().filter((file) => /^client\/src\/.*\.css$/u.test(file)).map(read).join('\n').replace(/\/\*[\s\S]*?\*\//gu, '').replace(/url\([^)]*\)/gu, '')
  const classes = new Set([...sheet.matchAll(/\.([a-zA-Z_][\w-]*)/gu)].map((found) => found[1]))
  for (const name of classes) {
    const part = /^(.*?)-(?:\d+|(?:enter|leave)(?:-active|-from|-to)|move)$/u.exec(name)
    if (!everything.includes(name) && !(part && everything.includes(part[1]))) {
      said.push(`the styles in client/src: nothing uses .${name}`)
    }
  }
  return said
}
