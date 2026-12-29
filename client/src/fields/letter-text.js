// Texts for emails that name fields of a record: how such a text is cut into pieces, what its fields are called, and which
// can be chosen. On the server a field stands in the text as {{partner_id.name}}; on the screen as a mark with its name.
import { fieldsOf } from '../shared/exchange.js'
import { firstInTurn } from '../shared/in-turn.js'

const KEPT_OUT = ['json', 'binary', 'one2many'] // nothing a person reads, or records that mean little by their names alone

// [{ text } or { path }], in their order.
export function piecesOf(text) {
  const out = []
  let rest = text || ''
  for (let found = /\{\{(.*?)\}\}/su.exec(rest); found; found = /\{\{(.*?)\}\}/su.exec(rest)) {
    out.push({ text: rest.slice(0, found.index) }, { path: found[1].trim() })
    rest = rest.slice(found.index + found[0].length)
  }
  return [...out, { text: rest }].filter((piece) => piece.path !== undefined || piece.text)
}

// A path as a person reads it, "Customer › Name"; as it stands where there is no such field, or none for them.
export async function labelOf(model, path) {
  const found = []
  const isUnknown = await firstInTurn(path.split('.'), async (name) => {
    const before = found.at(-1)
    const at = before ? before.type === 'many2one' && before.model : model
    const field = at && (await fieldsOf(at).catch(() => [])).find((one) => one.name === name)
    found.push(field)
    return !field
  })
  return isUnknown ? path : found.map((field) => field.label).join(' › ')
}

const nameable = (fields) => fields.filter((field) => !KEPT_OUT.includes(field.type) && !field.file).sort((one, other) => one.label.localeCompare(other.label))

// What can be chosen, as the field menu takes it: the model's fields, and within a link those of the record it leads to.
export async function choicesOf(model) {
  const fields = nameable(await fieldsOf(model))
  const inside = await Promise.all(fields.map((field) => (field.type === 'many2one' ? fieldsOf(field.model).catch(() => []) : [])))
  return fields.map((field, at) => ({ name: field.name, label: field.label, parts: inside[at].length ? ['', ...nameable(inside[at]).map(({ name, label }) => ({ name, label }))] : [] }))
}

// What stands in the box on the screen, as the server keeps it. A browser writes a new line in several ways, and one more
// at the end for the caret to stand in.
export function writtenIn(box) {
  const read = (node) => {
    if (node.nodeType === 3) {
      return node.data
    }
    if (node.dataset && node.dataset.path !== undefined) {
      return `{{${node.dataset.path}}}`
    }
    if (node.nodeName === 'BR') {
      return '\n'
    }
    let out = ''
    for (const child of node.childNodes) {
      out += (['DIV', 'P'].includes(child.nodeName) && out && !out.endsWith('\n') ? '\n' : '') + read(child)
    }
    return out
  }
  return read(box).replaceAll('​', '').replace(/\n+$/u, '')
}

// What a language is called in the reader's own: "fr_BE" is "Belgian French"; '' for what is no language.
export function languageName(code, reader = undefined) {
  try {
    const tag = String(code || '').replace('_', '-')
    const name = new Intl.DisplayNames(reader && [reader.replace('_', '-')], { type: 'language', fallback: 'none' }).of(tag)
    return name || ''
  } catch {
    return ''
  }
}
