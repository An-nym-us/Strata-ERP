// What changes to a record have in common, whether they are typed in its form or in its row of a
// list: which values changed, which are still missing, and what the model sets in answer.
import { api } from '../server/api.js'
import { idsOf, isMany, sameValue, toServer } from '../shared/format.js'
import { holds } from '../views/pyexpr.js'
import { askInTime, untilAnswered } from './saving-once.js'

// A field's value as the server takes it.
export const asSent = (value, field) => (isMany(field) ? idsOf(value) : toServer(value, field))

// The fields of `names` that were changed, as the server takes them. The lines of a one2many are saved by themselves. `chosen`
// (a Set) names what a new record was given since it opened: sent even where it is what the model starts with, for what goes
// unsaid the server may work out from the other values, and would keep something else than the screen shows.
export function changedValues(values, original, fields, names, chosen = new Set()) {
  const changed = names.filter((name) => !fields[name].readonly && fields[name].type !== 'one2many' && (chosen.has(name) || !sameValue(values[name], original[name], fields[name])))
  return Object.fromEntries(changed.map((name) => [name, asSent(values[name], fields[name])]))
}

// The fields shown by a view's tree with these values: name -> the attributes of each <field> that is
// not hidden, without looking inside a field's own lines (they belong to another model).
export function shownFields(arch, values) {
  const shown = new Map()
  const stack = [arch]
  while (stack.length) {
    const node = stack.pop()
    if (!node || !node.tag) {
      continue
    }
    const attrs = node.attrs || {}
    if (holds(attrs.invisible, values) || holds(attrs.column_invisible, values)) {
      continue
    }
    if (node.tag === 'field') {
      if (attrs.name) {
        shown.set(attrs.name, [...(shown.get(attrs.name) || []), attrs])
      }
      continue
    }
    for (let at = (node.children || []).length - 1; at >= 0; at -= 1) {
      stack.push(node.children[at])
    }
  }
  return shown
}

// Whether a field that has to be filled in is not: a yes or no always says something.
export const isUnfilled = (value, field) => field.type !== 'boolean' && (value === null || value === undefined || value === '' || (isMany(field) && !value.length))

// Which of `names` a person can fill in with these values (`open`), and which of those have to be (`required`): those the model
// says and those the view marks (`required="..."`), of a list of records only the latter. `arch`: the view's tree, or nothing to
// hold to the model's own required fields alone.
export function requiredFields(values, fields, names, arch) {
  const shown = arch ? shownFields(arch, values) : null
  const placesOf = (name) => (shown.get(name) || []).filter((attrs) => !holds(attrs.readonly, values))
  const open = names.filter((name) => !fields[name].readonly && (!shown || placesOf(name).length))
  const isRequired = (name) => (fields[name].required && !isMany(fields[name])) || Boolean(shown && placesOf(name).some((attrs) => holds(attrs.required, values)))
  return { open, required: open.filter(isRequired) }
}

// The fields that must have a value and have none, while they show and can be typed in. The lines of a one2many are kept by
// themselves, and looked at by themselves (missingInLines, lines.js).
export const missingFields = (values, fields, names, arch) =>
  requiredFields(values, fields, names.filter((name) => fields[name].type !== 'one2many'), arch).required.filter((name) => isUnfilled(values[name], fields[name]))

// What an action gives its new records: {'default_kind': 'company'} in its context, as in Odoo.
export const defaultsOf = (action) => Object.fromEntries(Object.entries((action && action.context) || {}).filter(([key]) => key.startsWith('default_')))

// What a link from outside may fill in of a new record: plain values (a text, a number, a yes or no) for fields the form
// shows and lets the person type in. Never a link to another record or a list of them (roles, companies), nor what the
// view (`arch`) hides, keeps read-only or shows as its status bar, which buttons move: `said` is a stranger's wish.
// `start`: the values the record has without it. What the view shows depends on the values, so what a value that is not
// taken would have opened is not taken either.
export function proposedBy(said, fields, names, arch, start) {
  const plain = ([name, value]) => names.includes(name) && !fields[name].readonly && !isMany(fields[name]) && !['many2one', 'reference'].includes(fields[name].type) && ['string', 'number', 'boolean'].includes(typeof value)
  let taken = Object.entries(said).filter(plain)
  for (;;) {
    const values = { ...start, ...Object.fromEntries(taken) }
    const shown = shownFields(arch, values)
    // review: only what the person sees and may change: a field on a hidden page, shown twice, or made readonly by a value of the same link
    const left = taken.filter(([name]) => (shown.get(name) || []).some((attrs) => attrs.widget !== 'statusbar' && !holds(attrs.readonly, values)))
    if (left.length === taken.length) {
      return Object.fromEntries(left)
    }
    taken = left
  }
}

// What the conditions, domains and contexts of a form's parts may name: its values and, for a line in it, those of the record
// it is a line of, as `parent`.
export const namesIn = (form) => (form.parent ? { ...form.values, parent: form.parent.values } : form.values)

// Whether an answer of the model says what a field holds: every one but a list that is kept here while the form is open. A list of links
// that only the model works out is not kept here, and a domain may ask for it ("[('product_id', 'in', priced_product_ids)]").
const isTakenOver = (field) => !isMany(field) || (field.type === 'many2many' && Boolean(field.readonly))

// What the model makes of a form that holds `values`, of which `sent` are told to it: the values it sets, and the warning it gave, if any.
async function answerOf(model, id, values, fields, sent, changed, beside) {
  const told = sent.filter((key) => Object.hasOwn(fields, key) && !fields[key].readonly && !isMany(fields[key])).map((key) => [key, toServer(values[key], fields[key])])
  const body = { ...(id ? { id } : {}), values: { ...Object.fromEntries(told), ...beside.values }, ...changed, ...(beside.context ? { context: beside.context } : {}) }
  try {
    const got = await untilAnswered(() => askInTime(model, 'onchange', body), () => false)
    return { values: Object.fromEntries(Object.entries(got.value || {}).filter(([key]) => Object.hasOwn(fields, key) && isTakenOver(fields[key]))), warning: got.warning || null }
  } catch (problem) {
    return { values: {}, warning: null, ...(problem.unanswered ? { unanswered: problem } : {}) } // a model that cannot react yet (a value still missing) says so when saving
  }
}

// Of what the model answered, what the record will hold once it is saved: the fields that are saved (`names`) and those the model
// works out by itself. A currency that is only read for its sign stays as it is, for nobody would tell the server of another.
export const keptAnswers = (answers, names, fields) => Object.fromEntries(Object.entries(answers).filter(([name]) => names.includes(name) || fields[name].readonly))

// The values a new record starts with: the model's own, then what it makes of them and of those `given` ({ default_kind: 'company' }: the
// action's and this page's own, never a stranger's),
// a context whose other keys the server alone reads; a field without one is empty. `own` are the first alone, `warning` is
// what the model warned of. `beside`: for a line, the values that place it in its record. `saved`: those of `names` that are saved.
export async function startingValues(model, fields, names, given, { beside = {}, saved = names } = {}) {
  const own = (await api.model(model, 'default_get', { context: given })).values || {}
  const values = {}
  for (const name of names) {
    values[name] = own[name] === undefined ? (isMany(fields[name]) ? [] : null) : own[name]
  }
  const chosen = Object.entries(defaultsOf({ context: given })).map(([key, value]) => [key.slice('default_'.length), value])
  const asked = Object.fromEntries(chosen.filter(([name]) => Object.hasOwn(fields, name)))
  const start = { ...values, ...asked }
  const made = await answerOf(model, 0, start, fields, names.filter((name) => start[name] !== null), {}, { values: beside, context: given })
  if (made.unanswered) {
    throw made.unanswered
  }
  return { own: values, values: { ...start, ...Object.fromEntries(Object.entries(keptAnswers(made.values, saved, fields)).filter(([name]) => names.includes(name))), ...asked }, warning: made.warning }
}

// The model's own reactions to a change of the field `name` (its onchange methods): the values it sets
// and the warning it gave, if any. `id` is 0 for a record not saved yet. What was typed (or set by a later reaction) while the
// answer was on its way stays: `values` is looked at again when it comes. `beside`: for a line, the { values } that place it in its
// record and the { context } its list gives. A name that is no field (a saved line's "id") is passed over. `unanswered`: the problem, where no
// answer came however often it was asked, so that what the model would have set is not known.
export async function reactions(model, id, values, fields, names, name, beside = {}) {
  if (!fields[name] || isMany(fields[name])) {
    return { values: {}, warning: null }
  }
  const before = { ...values }
  const got = await answerOf(model, id, values, fields, names, { field: name }, beside)
  const set = Object.entries(got.values).filter(([key]) => names.includes(key) && sameValue(values[key], before[key], fields[key]))
  return { ...got, values: Object.fromEntries(set) }
}
