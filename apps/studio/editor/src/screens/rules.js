// Rules about the fields of a record, [field, operator, value]: which of them can be asked, how one is put together from what was
// typed, and how they are said. Printed documents ask by their own ways (paper.js); what is on a screen only at times asks by
// those here, which are the ones ScreenRules.cpp takes. What an app wrote for the same is said in words too, as far as it can be read.
import { reactive } from 'vue'

import { operatorsFor, ofOneCompany } from '@client/search/conditions.js'
import { fromBox, toBox } from '@client/server/moments.js'
import { formatValue } from '@client/shared/format.js'
import { nameOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { namesAsked } from '@client/views/pyexpr.js'

export const MOST_RULES = 5 // of one thing, 20 values in a rule and 200 letters in one: as the server has them
export const MOST_VALUES = 20
const MOST_LETTERS = 200
const GREATEST = 1e15
export const INNER = ['id', 'display_name', '__last_update'] // there for the program, not for people

const isBare = (value) => value === false || value === null || value === undefined
const byLabel = (one, other) => one.label.localeCompare(other.label)

// ---- one rule ----

// "Cancelled or Done", by the names of choices or of records.
function valuesWords(values, field) {
  const choice = (value) => field.selection?.find((one) => one.value === value)?.label || t('a choice that is gone')
  return values.map((value) => (field.type === 'many2one' ? nameOf(field.model, value) : choice(value))).join(t(' or '))
}

// `any`: one of them is enough.
const joined = (words, any) => words.join(any ? t(' or ') : t(' and '))

// What can be done with rules where a field is asked in these ways: `waysOf(field)` gives them, [{ op, value, label(), fixed }];
// `takes(value)` says whether one that was typed can be kept.
export function rulesBy(waysOf, takes = () => true) {
  // Which of its ways a rule goes, -1 for one an app wrote that nobody could make here.
  const wayAt = ([, op, value], field) => waysOf(field).findIndex((way) => way.op === op && ('fixed' in way ? way.fixed === (isBare(value) ? false : value) : !isBare(value)))

  // The rule that was put together: a field, which of its ways, and what was typed; null while something is missing.
  function ruleFrom(field, way, typed) {
    const said = waysOf(field)[way]
    if ('fixed' in said) {
      return [field.name, said.op, said.fixed]
    }
    const value = said.value === 'number' ? Number(typed) : said.value === 'datetime' ? fromBox(typed) : typed
    const isMissing = Array.isArray(typed) ? !typed.length : String(typed ?? '').trim() === '' || isBare(value) || Number.isNaN(value)
    return isMissing || !takes(value) ? null : [field.name, said.op, value]
  }

  // "Status is Sales Order". A field behind a link goes by the link's name.
  function ruleWords(rule, fields) {
    const [path, op, value] = rule
    const field = fields[path]
    const name = (field || fields[path.split('.')[0]])?.label || path
    const way = field && waysOf(field)[wayAt(rule, field)]
    if (!way) {
      return `${name} ${op} ${isBare(value) ? '-' : value}`
    }
    return 'fixed' in way ? `${name} ${way.label()}` : `${name} ${way.label()} ${Array.isArray(value) ? valuesWords(value, field) : formatValue(value, field)}`
  }
  const rulesWords = (rules, fields, any = false) => joined(rules.map((rule) => ruleWords(rule, fields)), any)
  return { waysOf, wayAt, ruleFrom, ruleWords, rulesWords }
}

// The rows of a window in which rules are put together (RuleRows.vue): one for each of `rules`, about these `offered` fields. What
// cannot be made here is kept as it is, and can only be taken away.
export function ruleRows(rules, offered, { waysOf, wayAt, ruleFrom }) {
  const fieldOf = (line) => offered.find((one) => one.name === line.name)
  const lineOf = (rule) => {
    const field = fieldOf({ name: rule[0] })
    const way = field ? wayAt(rule, field) : -1
    if (way < 0) {
      return { rule }
    }
    const said = waysOf(field)[way]
    return { name: field.name, way, typed: 'fixed' in said ? '' : said.value === 'datetime' ? toBox(rule[2]) : Array.isArray(rule[2]) ? [...rule[2]] : String(rule[2]) }
  }
  const lines = reactive(rules.map(lineOf))
  const wayOf = (line) => waysOf(fieldOf(line))[line.way]
  const nothingFor = (way) => (['choices', 'records'].includes(way.value) ? [] : '')
  const add = (field = offered[0]) => lines.push({ name: field.name, way: 0, typed: nothingFor(waysOf(field)[0]) })
  // Another field, or another question about it: what was typed may not fit any more.
  const turn = (line, more) => {
    const was = wayOf(line).value
    Object.assign(line, more)
    line.typed = was === wayOf(line).value && !more.name ? line.typed : nothingFor(wayOf(line))
  }
  const made = () => lines.map((line) => line.rule || ruleFrom(fieldOf(line), line.way, line.typed))
  return { lines, offered, add, turn, fieldOf, wayOf, waysOf, made }
}

// ---- on a screen ----

const COMPARED = ['=', '!=', '>', '>=', '<', '<=']
// What each kind of field can be asked, beside whether anything is in it: numbers and a yes or no always have something. A link to a
// file or a picture can be asked nothing.
const ASKED = { selection: ['in', 'not in'], many2one: ['in', 'not in'], char: ['=', '!='], integer: COMPARED, float: COMPARED, monetary: COMPARED, date: COMPARED, datetime: COMPARED, boolean: [], text: [], one2many: [], many2many: [] }
const ALWAYS_FULL = ['integer', 'float', 'monetary']
const SAID = { selection: { in: () => t('is'), 'not in': () => t('is not') }, many2one: { in: () => t('is'), 'not in': () => t('is not') } }
export function screenWaysOf(field) {
  const asked = field.file ? null : ASKED[field.type]
  const fits = (way) => !way.today && !way.two && !way.branch && ('fixed' in way ? !ALWAYS_FULL.includes(field.type) : asked.includes(way.op))
  return asked ? operatorsFor(field).filter(fits).map((way) => ({ ...way, label: SAID[field.type]?.[way.op] || way.label })) : []
}
// What the server can write into a view: a text has one kind of quotes at the most.
const isWritable = (value) => {
  if (Array.isArray(value)) {
    return value.length <= MOST_VALUES
  }
  return typeof value === 'number' ? Math.abs(value) <= GREATEST : [...value].length <= MOST_LETTERS && !(value.includes("'") && value.includes('"'))
}
export const screenRules = rulesBy(screenWaysOf, isWritable)
// The fields a rule on a screen can be about, by their labels.
export const askedOn = (fields) => Object.values(fields).filter((field) => !INNER.includes(field.name) && !ofOneCompany(field) && screenWaysOf(field).length).sort(byLabel)

// ---- what an app wrote ----

const SIGNS = /\s*(?:(-?\d+(?:\.\d+)?)|'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)"|([A-Za-z_][\w.]*)|(==|!=|<=|>=|[<>()[\],]))/yu
const WORDS = { True: true, False: false, None: false }
const MOST_PARTS = 10 // comparisons of one text: more than that nobody reads

// The text as its signs, [{ value } | { word } | { sign }], null where something else is in it.
function signsOf(text) {
  const signs = []
  for (SIGNS.lastIndex = 0; text.slice(SIGNS.lastIndex).trim();) {
    const found = SIGNS.exec(text)
    if (!found) {
      return null
    }
    const [, number, single, double, word, sign] = found
    const said = single ?? double
    signs.push(number === undefined ? said === undefined ? word in WORDS ? { value: WORDS[word] } : word ? { word } : { sign } : { value: said.replace(/\\(.)/gu, '$1') } : { value: Number(number) })
  }
  return signs
}
const isSign = (one, sign) => one?.sign === sign
const isWord = (one, word) => one?.word === word
const isName = (one) => Boolean(one?.word) && !['and', 'or', 'not', 'in'].includes(one.word)

// The values of a list between brackets, null where it is none.
function listFrom(signs) {
  const [first, ...rest] = signs
  const last = rest.pop()
  const isList = (isSign(first, '(') && isSign(last, ')')) || (isSign(first, '[') && isSign(last, ']'))
  const fits = rest.every((one, at) => (at % 2 ? isSign(one, ',') : 'value' in one))
  return isList && rest.length && fits ? rest.filter((one) => 'value' in one).map((one) => one.value) : null
}
// One comparison as a rule, null for anything else.
function comparisonFrom(signs) {
  if (isSign(signs[0], '(') && isSign(signs.at(-1), ')')) {
    return comparisonFrom(signs.slice(1, -1))
  }
  if (isWord(signs[0], 'not') && signs.length === 2 && isName(signs[1])) {
    return [signs[1].word, '=', false]
  }
  const [name, how, value] = signs
  if (!isName(name)) {
    return null
  }
  if (signs.length === 1) {
    return [name.word, '!=', false]
  }
  if (signs.length === 3 && 'value' in value && how.sign && !['(', ')', '[', ']', ','].includes(how.sign)) {
    return [name.word, isSign(how, '==') ? '=' : how.sign, value.value]
  }
  const isNone = isWord(how, 'not') && isWord(value, 'in')
  const list = isNone || isWord(how, 'in') ? listFrom(signs.slice(isNone ? 3 : 2)) : null
  return list && [name.word, isNone ? 'not in' : 'in', list]
}
// A condition an app wrote as { rules, any }: one chain of comparisons that are joined all by "and" or all by "or", ten at the most.
// Null for all else.
export function rulesWritten(text) {
  const signs = signsOf(text) || []
  const parts = [[]]
  const joinedBy = new Set()
  let depth = 0
  for (const one of signs) {
    depth += isSign(one, '(') ? 1 : isSign(one, ')') ? -1 : 0
    if (!depth && (isWord(one, 'and') || isWord(one, 'or'))) {
      joinedBy.add(one.word)
      parts.push([])
    } else {
      parts.at(-1).push(one)
    }
  }
  const rules = joinedBy.size < 2 && parts.length <= MOST_PARTS && signs.length ? parts.map(comparisonFrom) : [null]
  return rules.every(Boolean) ? { rules, any: joinedBy.has('or') } : null
}

// An app's rule as one that could be made here, so that it is said in the same words.
function asMade([name, op, value], field) {
  const isYesNo = field?.type === 'boolean' && ['=', '!='].includes(op) && typeof value === 'boolean'
  if (isYesNo) {
    return [name, '=', (op === '=') === value]
  }
  const isChoice = ['selection', 'many2one'].includes(field?.type) && ['=', '!='].includes(op) && value !== false
  return isChoice ? [name, op === '=' ? 'in' : 'not in', [value]] : [name, op, value]
}
// Whether a rule only asks if there is anything.
const asksForAny = ([, op, value]) => value === false && ['=', '!='].includes(op)
// An app's rule in words. A number always has something in it, so there it is asked whether that is 0; and a record has its `id` once
// it is saved.
function wordsWritten(rule, known) {
  const [name, op] = rule
  const field = known[name]
  if (asksForAny(rule) && name === 'id') {
    return op === '=' ? t('it is not saved yet') : t('it is saved')
  }
  if (asksForAny(rule) && ALWAYS_FULL.includes(field.type)) {
    return op === '=' ? t('{0} is 0', field.label) : t('{0} is not 0', field.label)
  }
  return screenRules.ruleWords(asMade(rule, field), known)
}
// What an app's condition says, { when: 'Status is Done' }, or where it cannot be said, what it hangs on: { from: 'Status, Type' }.
// `parents`: for a column, the fields of the record the lines are in.
export function appWords(text, fields, parents = {}) {
  const inParent = Object.fromEntries(Object.values(parents).map((field) => [`parent.${field.name}`, field]))
  const known = { ...fields, ...inParent }
  const read = rulesWritten(text)
  if (read && read.rules.every((rule) => known[rule[0]] || (rule[0] === 'id' && asksForAny(rule)))) {
    return { when: joined(read.rules.map((rule) => wordsWritten(rule, known)), read.any), from: '' }
  }
  const { own, parent } = namesAsked(text)
  const called = [...own.map((name) => (name === 'context' ? t('from where the screen was opened') : fields[name]?.label || name)), ...parent.map((name) => parents[name]?.label || name)]
  return { when: '', from: [...new Set(called)].join(', ') }
}
