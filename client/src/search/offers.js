// What the search bar offers for a model. What its search view says comes first; what the view leaves out is made of the
// model's own list and fields, so that every screen can be searched, filtered and grouped the same way without a line written
// for it. And what is offered for the words a person types: "Customer: acme", one line for each field that can hold them.
import { or } from '../shared/domain.js'
import { formatDate, formatNumber, usualWays, valueOfFace } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { written } from '../views/pyexpr.js'
import { listColumns, searchParts } from '../views/views.js'
import { groupable, ofOneCompany } from './conditions.js'

const TEXTS = ['char', 'text', 'html']
const LINKS = ['many2one', 'one2many', 'many2many']
const NUMBERS = ['integer', 'float', 'monetary']
const MOMENTS = ['date', 'datetime']
const MOST_FIELDS = 10 // offered for what is typed: more would push the list off a phone's screen
const MOST_DATES = 3
const MOST_GROUPS = 6
const ARCHIVED = 'field:active' // no filter of a view is called so: its names are words

// A view that says nothing of dates gets those its list shows (or, where it shows none, those the records have), and when a
// record was made.
function addDates(parts, listed, fields) {
  if (parts.dates.length) {
    return
  }
  const made = Object.hasOwn(fields, 'create_date') ? [fields.create_date] : []
  const dates = (some) => some.filter((field) => MOMENTS.includes(field.type) && field.searchable)
  const shown = dates([...parts.groups.map((group) => fields[group.field]), ...listed])
  const found = [...(shown.length ? shown : dates(Object.values(fields).filter((field) => field.name !== 'write_date' && field.name !== 'create_date'))), ...dates(made)]
  const different = found.filter((field, at) => found.indexOf(field) === at)
  const kept = different.length > MOST_DATES ? [...different.filter((field) => !made.includes(field)).slice(0, MOST_DATES - made.length), ...made] : different
  parts.dates.push(...kept.map((field) => ({ name: `field:${field.name}`, label: field.label, field: field.name, attrs: {} })))
}

// What the search bar of these screens offers: the search view's parts, and what it leaves out taken from the list.
export function offersOf(screens, names = {}) {
  const { fields } = screens
  const parts = searchParts(screens.search, fields, names)
  parts.groups = parts.groups.filter((group) => !ofOneCompany(fields[group.field]))
  const listed = screens.list ? listColumns(screens.list, fields).map((column) => column.field).filter((field) => !ofOneCompany(field)) : []
  if (!parts.textFields.some((name) => TEXTS.includes(fields[name].type)) && fields.name && fields.name.type === 'char' && fields.name.searchable) {
    parts.textFields.push('name')
  }
  const more = [...parts.textFields.map((name) => fields[name]), ...listed].filter((field) => field.searchable && field.type !== 'binary' && field.type !== 'json' && field.type !== 'reference')
  for (const field of more) {
    if (parts.fields.length < MOST_FIELDS && !parts.fields.some((one) => one.name === field.name)) {
      parts.fields.push({ name: field.name, label: field.label, field, domain: '', operator: '' })
    }
  }
  addDates(parts, listed, fields)
  if (!parts.groups.length) {
    const fit = listed.filter((field) => groupable(field) && ['many2one', 'many2many', 'selection', 'boolean', ...MOMENTS].includes(field.type))
    parts.groups.push(...fit.slice(0, MOST_GROUPS).map((field) => ({ name: `field:${field.name}`, label: field.label, field: field.name, by: MOMENTS.includes(field.type) ? 'month' : '' })))
  }
  const speaksOfActive = parts.filters.some((filter) => JSON.stringify(filter.domain).includes('"active"'))
  if (!speaksOfActive && Object.hasOwn(fields, 'active') && fields.active.type === 'boolean' && fields.active.searchable) {
    parts.filters.push({ name: ARCHIVED, label: t('Archived'), domain: [['active', '=', false]], set: ARCHIVED })
  }
  return parts
}
// ---- the words a person types -------------------------------------------------------------

// A number as the person writes them ("1,234.5" or "1.234,5"); null for anything else.
export function readNumber(text) {
  const { decimal } = usualWays()
  const plain = text.trim().replace(decimal === ',' ? /[.\s\u00a0']/gu : /[,\s\u00a0']/gu, '').replace(',', '.')
  return /^-?(\d+\.?\d*|\.\d+)$/u.test(plain) && Number.isFinite(Number(plain)) ? Number(plain) : null
}

// A day as the person writes them, "12/31/2026", "31.12.2026" or "2026-12-31", as the server does; null for anything else.
export function readDay(text) {
  const match = /^(\d{1,4})[-/.](\d{1,2})[-/.](\d{1,4})$/u.exec(text.trim())
  if (!match) {
    return null
  }
  const parts = match.slice(1).map(Number)
  const way = match[1].length === 4 ? 'iso' : usualWays().dates
  const [year, month, day] = way === 'iso' ? parts : way === 'dmy' ? [parts[2], parts[1], parts[0]] : [parts[2], parts[0], parts[1]]
  const full = match[3].length === 2 && way !== 'iso' ? 2000 + year : year
  const at = new Date(Date.UTC(full, month - 1, day))
  return full >= 1000 && at.getUTCMonth() === month - 1 && at.getUTCDate() === day ? at.toISOString().slice(0, 10) : null
}

// How a value looked for in a field reads: a choice by its label, a day and a number as the person writes them.
function shownValue(field, value) {
  if (field.type === 'selection') {
    return ((field.selection || []).find((choice) => choice.value === value) || { label: String(value) }).label
  }
  if (field.type === 'boolean') {
    return value ? t('Yes') : t('No')
  }
  if (MOMENTS.includes(field.type)) {
    return formatDate(value)
  }
  return typeof value === 'number' ? formatNumber(value, Number.isInteger(value) ? 0 : 2) : String(value)
}

// What one field can make of the text: the values it could stand for, none where it cannot hold it.
function readingsOf(field, text) {
  const only = (value) => (value === null ? [] : [value])
  if (NUMBERS.includes(field.type)) {
    const number = readNumber(text)
    return field.type === 'integer' && !Number.isInteger(number) ? [] : only(number)
  }
  if (MOMENTS.includes(field.type)) {
    return only(readDay(text))
  }
  if (field.type === 'selection') {
    return (field.selection || []).filter((choice) => String(choice.label).toLowerCase().includes(text.toLowerCase())).map((choice) => choice.value)
  }
  if (field.type === 'boolean') {
    return [true, false].filter((value) => shownValue(field, value).toLowerCase().startsWith(text.toLowerCase()))
  }
  return [text]
}

const labelsOf = (parts) => parts.textFields.map((name) => (parts.fields.find((one) => one.name === name) || { label: name }).label).join(` ${t('or')} `)

// The lines offered for a typed text: [{ key, label: the field's, shown: what is looked for, word, model: of a link, whose records can be
// chosen from }]. The first, which Enter takes, looks in every text field of the view at once.
export function suggestionsFor(parts, typed) {
  const text = typed.trim()
  if (!text) {
    return []
  }
  const out = parts.textFields.length > 1 ? [{ key: '', label: labelsOf(parts), shown: text, word: { f: '', v: text } }] : []
  for (const one of parts.fields) {
    out.push(...readingsOf(one.field, text).map((v) => ({ key: `${one.name}/${v}`, label: one.label, shown: shownValue(one.field, v), word: { f: one.name, v }, model: LINKS.includes(one.field.type) && !one.domain ? one.field.model : '' })))
  }
  // With one text field that one looks as Enter always did.
  const only = parts.textFields.length === 1 && out.findIndex((one) => one.word.f === parts.textFields[0])
  return only > 0 ? [out[only], ...out.filter((_, at) => at !== only)] : out
}

// ---- what the words ask for ----------------------------------------------------------------

// The words an address holds (`s`): [{ f: field, v: value }] or [{ f, id, l: the record's name }]. One that was typed wrong, or
// names a field that is not offered to this person, says nothing.
export function readWords(text, parts, fields) {
  let said
  try {
    said = JSON.parse(text || '[]')
  } catch {
    return []
  }
  const isPlain = (value) => ['string', 'number', 'boolean'].includes(typeof value)
  const isWord = (one) => {
    if (!one || typeof one !== 'object' || typeof one.f !== 'string') {
      return false
    }
    if (one.f === '') {
      return parts.textFields.length > 0 && typeof one.v === 'string'
    }
    const field = Object.hasOwn(fields, one.f) && fields[one.f].searchable ? fields[one.f] : null
    return Boolean(field) && ('id' in one ? Number.isInteger(one.id) && LINKS.includes(field.type) : isPlain(one.v))
  }
  return Array.isArray(said) ? said.filter(isWord) : []
}

const partOf = (parts, fields, name) => parts.fields.find((one) => one.name === name) || { name, label: fields[name].label, field: fields[name], domain: '', operator: '' }

// The conditions of one word.
function wordDomain(word, parts, fields, names) {
  if (word.f === '') {
    return or(...parts.textFields.map((name) => wordDomain({ f: name, v: word.v }, parts, fields, names)))
  }
  const { field, name, domain, operator } = partOf(parts, fields, word.f)
  if ('id' in word) {
    return [[name, operator || 'in', operator ? word.id : [word.id]]]
  }
  if (domain) {
    const said = written(domain, { ...names, self: word.v }, null)
    if (Array.isArray(said)) {
      return said
    }
  }
  if (field.type === 'datetime') { // a day, from its first moment to its last on the person's clock
    const start = Date.parse(`${word.v}T00:00:00Z`)
    return Number.isNaN(start) ? [[name, '=', word.v]] : [[name, '>=', valueOfFace(start, 'datetime')], [name, '<', valueOfFace(start + 86400000, 'datetime')]]
  }
  if (TEXTS.includes(field.type) || LINKS.includes(field.type)) {
    return [[name, TEXTS.includes(field.type) && operator ? operator : 'ilike', word.v]]
  }
  return [[name, '=', word.v]]
}

// The words of the same field together: [{ f, label, words, domain }], any of its words being enough.
export function wordGroups(words, parts, fields, names) {
  const groups = new Map()
  for (const word of words) {
    groups.set(word.f, [...(groups.get(word.f) || []), word])
  }
  return [...groups].map(([f, own]) => ({ f, label: f === '' ? labelsOf(parts) : partOf(parts, fields, f).label, words: own, domain: or(...own.map((word) => wordDomain(word, parts, fields, names))) }))
}

// How a word reads in the search bar; `nameOf` names a record that the address holds by its number alone.
export function shownWord(word, fields, nameOf) {
  const field = fields[word.f]
  return 'id' in word ? word.l || nameOf(field.model, word.id) : field ? shownValue(field, word.v) : word.v
}
