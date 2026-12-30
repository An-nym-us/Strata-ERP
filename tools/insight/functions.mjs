// The functions Strata Insight follows: which there are, where each stands, and the number it is known by while it runs. The number
// comes from the file and the name, not from the line, so a change in one file leaves those of the others as they were.
import { cppSymbols } from '../lib.mjs'

const PRIME = 16777619
const START = 2166136261
const LAST_NUMBER = 0xFFFFFFFE

// A number for a text (FNV-1a), never 0: that says "it ended" in a recording (server/InsightHost.cpp).
export function numberOf(text) {
  let number = START
  for (const byte of new TextEncoder().encode(text)) {
    number = Math.imul(number ^ byte, PRIME) >>> 0
  }
  return (number % LAST_NUMBER) + 1
}

// Gives each function of a file its `id`. Several of one name are told apart by their order in the file.
export function numbered(file, functions) {
  const seen = new Map()
  return functions.map((one) => {
    const at = seen.get(one.name) || 0
    seen.set(one.name, at + 1)
    return { ...one, file, id: numberOf(`${file} ${one.name} ${at}`) }
  })
}

// Which part of Strata a file belongs to, as the page colours them.
export function layerOf(file) {
  if (file.startsWith('client/')) {
    return 'client'
  }
  return file.startsWith('apps/') && !file.startsWith('apps/base/') ? 'app' : 'engine'
}

// The line the declaration begins on that ends on line `at`: a constructor's members stand below it, and long parameters too.
function firstLine(lines, at) {
  let first = at
  while (first > 0 && !/^\s*$|[;{}]\s*$|^\s*(?:\/\/|#|public:|private:|protected:|STRATA_)/u.test(lines[first - 1])) {
    first -= 1
  }
  return first
}

// The line of the brace that closes the body opened on line `open`: the first one as deep as it (.clang-format sees to that).
function closingLine(lines, open) {
  const end = `${/^\t*/u.exec(lines[open])[0]}}`
  const found = lines.findIndex((line, at) => at > open && line.startsWith(end) && !/^\w/u.test(line.slice(end.length)))
  return found < 0 ? open : found
}

// How a function is called in full: with the class or the space it belongs to, where its declaration does not say it itself.
function fullName(declared, symbol) {
  const written = /([\w~]+(?:::[\w~]+)*)\s*\(/u.exec(declared.replace(/^.*?\b(?=[\w~:]+\s*\()/u, ''))
  const isMadeOfWords = written && !/^(?:decltype|noexcept|requires|alignas)$/u.test(written[1])
  const own = declared.includes('operator') ? symbol.name : isMadeOfWords ? written[1] : symbol.name
  const plain = own.replace(/_Implementation$/u, '')
  return plain.includes('::') || !symbol.parents.length ? plain : `${symbol.parents.join('::')}::${plain}`
}

// The model a class is, `+` and the class it adds to, or '' for neither.
const modelOf = ({ model, extends: other }) => (typeof model === 'string' ? model : other ? `+${other}` : '')

// The methods the classes of a C++ file declare, under the names apps and buttons call them by: { name, odoo, model }. The body of one
// may stand in another file, where only the class is named.
export function declaredMethods(text) {
  const models = new Map(cppSymbols(text).filter((one) => one.kind === 'type').map((one) => [one.name, modelOf(one)]))
  let owner = ''
  return text.split('\n').flatMap((line) => {
    owner = /^\s*(?:struct|class)\s+(\w+)\b[^;]*$/u.exec(line)?.[1] ?? owner
    const found = /^\s*STRATA_(?:METHOD|CONSTRAINS|ONCHANGE)\("([^"]+)",\s*(\w+)/u.exec(line)
    return found && models.has(owner) ? [{ name: `${owner}::${found[2]}`, odoo: found[1], model: models.get(owner) }] : []
  })
}

// Every function of a C++ file: { name, odoo, model, line, open, end, declared, said }, the lines counted from 1. `open` is the line of
// its first brace.
export function serverFunctions(text) {
  const lines = text.split('\n')
  const symbols = cppSymbols(text)
  const models = new Map(symbols.filter((one) => one.kind === 'type').map((one) => [one.name, modelOf(one)]))
  return symbols
    .filter((one) => one.kind === 'function' && (lines[one.line + 1] || '').trim() === '{')
    .map((one) => {
      const first = firstLine(lines, one.line)
      const declared = lines.slice(first, one.line + 1).map((line) => line.trim()).join(' ')
      return { name: fullName(declared, one), odoo: one.odoo || '', model: models.get(one.parents.at(-1)) || '', line: first + 1, open: one.line + 2, end: closingLine(lines, one.line + 1) + 1, declared, said: one.said || '' }
    })
}
