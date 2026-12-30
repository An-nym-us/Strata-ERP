// Export and import as the screens need them: which columns there are to choose from, which column
// of a file is meant for which field, how the file writes its days and numbers, and files saved to
// the person's computer. The server reads and writes the files themselves.
import { api } from '../server/api.js'
import { t } from './texts.js'

export const MOST_BYTES = 20 * 1024 * 1024 // of a file: a request to the server holds 32 MB, and a file grows by a third on the way

const asked = new Map() // what was asked of each model, once; a refusal is not kept
const askOnce = (what, ask) => {
  if (!asked.has(what)) {
    asked.set(what, ask())
    asked.get(what).catch(() => asked.delete(what))
  }
  return asked.get(what)
}
export const fieldsOf = (model) => askOnce(model, async () => (await api.model(model, 'fields_get', {})).fields)
// The field a model's records are called by, where this person can search it for a piece of text; '' where there is none. Taken
// from what the server says of the model.
export const nameFieldIn = ({ name_field: name, fields }) => (fields.some((field) => field.name === name && field.searchable && ['char', 'text'].includes(field.type)) ? name : '')
export const nameFieldOf = (model) => askOnce(`the name of ${model}`, async () => nameFieldIn(await api.describe(model)))
// Another language, another person: the labels and the fields may be others.
export const forgetFields = () => asked.clear()

const byLabel = (one, other) => one.label.localeCompare(other.label)
const isFile = (field) => field.type === 'binary'

// What a file can be given of a model's records: [{ name, label, model }], `model` where one can go deeper.
export const exportable = (fields) => fields.filter((field) => !isFile(field)).map((field) => ({ name: field.name, label: field.label, model: field.model || '' })).sort(byLabel)

// What a column of a file can be for: [{ name: path, label, type }]. `childrenOf(model)` gives the fields of a list's own records.
export function importable(fields, childrenOf = () => []) {
  const out = []
  const add = (field, path, label) => {
    if (field.readonly || isFile(field)) {
      return
    }
    out.push({ name: path + field.name, label: label + field.label, type: field.type })
    if (field.model) {
      out.push({ name: `${path}${field.name}/id`, label: `${label}${field.label} / ${t('External ID')}`, type: 'char' })
      out.push({ name: `${path}${field.name}/.id`, label: `${label}${field.label} / ${t('ID')}`, type: 'integer' })
    }
  }
  for (const field of fields) {
    if (field.type !== 'one2many') {
      add(field, '', '')
    } else if (!field.readonly) {
      for (const child of childrenOf(field.model)) {
        if (child.type !== 'one2many' && child.name !== field.inverse) {
          add(child, `${field.name}/`, `${field.label} / `)
        }
      }
    }
  }
  out.sort(byLabel)
  return [{ name: 'id', label: t('External ID'), type: 'char' }, { name: '.id', label: t('ID'), type: 'integer' }, ...out]
}

// The field a column fills, however it names the record: a link is said once, by its name, 'x/id' or 'x/.id'.
export const rootOf = (name) => (/^\.?id$/u.test(name) ? 'id' : name.replace(/\/\.?id$/u, ''))

const plain = (text) => String(text).toLowerCase().replace(/[_*]/gu, ' ').replace(/\s*\/\s*/gu, '/').replace(/\s+/gu, ' ').trim()

// Which field each column is meant for, by what stands above it: the field's own name or its label. '' where none fits.
export function matched(heads, options) {
  const taken = new Set()
  return heads.map((head) => {
    const said = plain(head)
    const fits = said && (options.find((one) => one.name === String(head).trim()) || options.find((one) => plain(one.label) === said) || options.find((one) => plain(one.name) === said))
    if (!fits || taken.has(rootOf(fits.name))) {
      return ''
    }
    taken.add(rootOf(fits.name))
    return fits.name
  })
}

// The first few different things a column says. `texts`: leaves out what the file holds as numbers.
export function samplesOf(rows, at, most = 3, texts = false) {
  const seen = new Set()
  for (let row = 0; row < rows.length && row < 1000 && seen.size < most; row += 1) {
    const cell = rows[row][at] ?? ''
    const said = String(cell).trim()
    if (said && !(texts && typeof cell === 'number')) {
      seen.add(said)
    }
  }
  return [...seen]
}

// In what order days are written: 'iso' where none begins with a day or a month, else what a number over 12 says, else `usual`.
function dayOrder(days, usual) {
  const parts = days.map((text) => /^(\d{1,2})[/.-](\d{1,2})[/.-]\d{2,4}/u.exec(text)).filter(Boolean)
  const isOver = (at) => parts.some((part) => Number(part[at]) > 12)
  if (parts.length === 0) {
    return 'iso'
  }
  const guess = usual === 'iso' ? 'dmy' : usual
  return isOver(1) ? 'dmy' : isOver(2) ? 'mdy' : guess
}

// How a file writes its days and its numbers, from what the columns for such fields say:
// { dates: 'iso' | 'dmy' | 'mdy', decimal: '.' | ',' }. Where the file leaves it open, `usual` holds.
export function waysOf(rows, names, options, usual) {
  const typeOf = new Map(options.map((one) => [one.name, one.type]))
  const said = (types) => names.flatMap((name, at) => (types.includes(typeOf.get(name)) ? samplesOf(rows, at, 1000, true) : []))
  const dates = dayOrder(said(['date', 'datetime']), usual.dates)
  const numbers = said(['float', 'monetary'])
  const comma = numbers.some((text) => /,\d*$/u.test(text) && !/^[-+]?\d{1,3}(,\d{3})+$/u.test(text))
  const point = numbers.some((text) => /\.\d*$/u.test(text) && !/^[-+]?\d{1,3}(\.\d{3})+$/u.test(text))
  return { dates, decimal: comma === point ? usual.decimal : comma ? ',' : '.' }
}

// The columns that are for a field, as the server takes them, and which column of the file each is.
export function usedOf(rows, names) {
  const columns = names.map((name, at) => (name ? at : -1)).filter((at) => at >= 0)
  return { columns, fields: columns.map((at) => names[at]), rows: rows.map((row) => columns.map((at) => row[at] ?? '')) }
}

// The lines that were not saved, as they stood in the file, with what was wrong beside them: to be
// put right and imported again. `said`: the server's problems, by row.
export function badLines(heads, rows, failed, said) {
  const width = failed.reduce((most, row) => Math.max(most, rows[row].length), heads.length)
  const filled = (row) => [...row, ...Array(width - row.length).fill('')]
  const why = new Map()
  for (const one of said.filter((problem) => !problem.warning)) {
    why.set(one.row, why.has(one.row) ? `${why.get(one.row)}; ${one.message}` : one.message)
  }
  return [[...filled(heads), t('Problem')], ...failed.map((row) => [...filled(rows[row]), why.get(row) || ''])]
}

// Takes back one value given to many records: { id: value before }, and the value they were given. Only
// a record that still holds it is put back, so that what somebody did since stays. Gives how many could not be.
export async function putBack(model, field, before, given, asSent) {
  const same = (one, other) => JSON.stringify(Array.isArray(one) ? [...one].sort() : one) === JSON.stringify(Array.isArray(other) ? [...other].sort() : other)
  // asked once: to compare with what was sent
  const now = (await api.model(model, 'search', { domain: [['id', 'in', [...before.keys()]]], fields: [field], limit: 0, active_test: false })).records
  const each = now.filter((record) => same(asSent(record[field]), given)).map((record) => ({ id: record.id, values: { [field]: before.get(record.id) } }))
  let failed = before.size - each.length
  const write = async (some) => {
    if (some.length) {
      try {
        await api.model(model, 'write', { each: some })
      } catch {
        // One of them is refused, and none was written: halves, until it stands alone.
        if (some.length === 1) {
          failed += 1
        } else {
          await write(some.slice(0, some.length / 2))
          await write(some.slice(some.length / 2))
        }
      }
    }
  }
  await write(each)
  return failed
}

// A file the server made ({ name, data in base64 }), saved as the browser saves downloads.
export function saveFile({ name, data }) {
  const bytes = Uint8Array.from(atob(data), (ch) => ch.charCodeAt(0))
  const link = document.createElement('a')
  link.href = URL.createObjectURL(new Blob([bytes]))
  link.download = name
  link.click()
  setTimeout(() => URL.revokeObjectURL(link.href), 60000)
}

// A file the person chose, as base64 text.
export const bytesOf = (file) =>
  new Promise((done, fail) => {
    const reader = new FileReader()
    reader.onload = () => done(String(reader.result).split(',')[1] || '')
    reader.onerror = () => fail(new Error(t('The file could not be read.')))
    reader.readAsDataURL(file)
  })

// A pivot table as rows of cells: the groups across the top on lines of their own, the rows' names set in by their level.
export function pivotRows(rows, columns, measures, valueOf) {
  const wide = (cells) => ['', ...cells]
  const deep = Math.max(0, ...columns.map((column) => column.names.length))
  const heads = Array.from({ length: deep }, (_, level) => wide(columns.flatMap((column) => measures.map(() => column.names[level] || (level === 0 ? t('Total') : '')))))
  return [...heads, wide(columns.flatMap(() => measures.map((one) => one.label))), ...rows.map((row) => ['  '.repeat(row.depth) + row.label, ...columns.flatMap((column) => measures.map((_, index) => valueOf(row, column, index)))])]
}
