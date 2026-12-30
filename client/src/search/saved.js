// Searches people keep under a name (the server's ir.filters): their own, and those shared with them or their company. The
// server gives only those the person may use (get_filters); what one holds is used as a custom filter is: an ordinary
// search, which the server checks as every search. They are kept in `state.searches`, by model, for every screen of it.
import { api, session } from '../server/api.js'
import { idsOf } from '../shared/format.js'
import { rememberName, state } from '../shared/store.js'

// What a kept text says, or `otherwise` where it says nothing that can be used.
const parsed = (text, otherwise) => {
  try {
    const said = JSON.parse(text)
    return said === null || typeof said !== 'object' ? otherwise : said
  } catch {
    return otherwise
  }
}
const texts = (list) => (Array.isArray(list) ? list : [list]).filter((one) => typeof one === 'string' && one)

// One kept search as the search bar uses it: { id, name, domain, groups: ["partner_id", "date:month"], order, own, first:
// whether screens start with it, action: the only one that does, or 0, broken: one's own that looks at what is not there any
// more, which can only be deleted }. Null when its conditions are not a list.
export function readSaved(record) {
  if (record.broken === true) {
    return { id: record.id, name: record.name, domain: [], groups: [], order: '', own: true, first: false, action: 0, broken: true }
  }
  const domain = parsed(record.domain, null)
  if (!Array.isArray(domain)) {
    return null
  }
  const context = parsed(record.context, {})
  return { id: record.id, name: record.name, domain, groups: texts(context.group_by), order: texts(parsed(record.sort || '[]', [])).join(', '), own: record.own === true, first: record.is_default === true, action: Number(record.action_id) || 0, broken: false }
}

// Asks for the searches kept for `model`; null where the person may not keep any.
export async function loadSaved(model) {
  let found = null
  try {
    const got = JSON.parse(await api.call('ir.filters', [], 'get_filters', [model], true))
    found = Array.isArray(got) ? got.map(readSaved).filter(Boolean) : []
  } catch {
    // no right to keep any
  }
  state.searches[model] = found
  return found
}

// Those known already, asked for the first time and looked at again behind the screen each time after.
export async function savedFor(model) {
  const again = loadSaved(model)
  return model in state.searches ? state.searches[model] : again
}

// The search the screens of `action` start with: the person's own before one that is everybody's, the one kept last of two.
export function firstOf(saved, action) {
  const fit = (saved || []).filter((one) => one.first && (!one.action || one.action === action)).sort((one, other) => other.id - one.id)
  return fit.find((one) => one.own) || fit[0] || null
}

// What is kept of a search: `domain`, `groups` as the server takes them, `order`.
const valuesOf = ({ domain, groups, order }) => ({ domain: JSON.stringify(domain), context: JSON.stringify(groups.length ? { group_by: groups } : {}), sort: JSON.stringify(order ? [order] : []) })
const workingIn = () => (session.user.allowed_company_ids || [])[0] || null

// Keeps what is searched for now under `name`: `first` for the screens of `action` to start with it, `everyone` in the company to have it.
export const keepSearch = (model, search, { name, first, everyone, action }) =>
  api.model('ir.filters', 'create', { values: { name, model_id: model, ...valuesOf(search), is_default: Boolean(first), action_id: Number(action) || 0, ...(everyone ? { company_id: workingIn() } : {}) } })

export const forgetSearch = (id) => api.model('ir.filters', 'unlink', { ids: [id] })

// What can be changed of one's own kept search: { name, first, people: ids, company: id or 0 }.
export async function settingsOf(id) {
  // asked once: as the dialog opens
  const [record] = (await api.model('ir.filters', 'read', { ids: [id], fields: ['name', 'is_default', 'user_ids', 'company_id'] }, true)).records
  for (const one of record.user_ids || []) {
    if (one && one.id) {
      rememberName('res.users', one.id, one.name)
    }
  }
  return { name: record.name, first: Boolean(record.is_default), people: idsOf(record.user_ids), company: (record.company_id && record.company_id.id) || 0 }
}
export const changeSaved = (id, { name, first, people, company }, action) =>
  api.model('ir.filters', 'write', { ids: [id], values: { name, is_default: first, user_ids: people, company_id: company || null, ...(first ? { action_id: Number(action) || 0 } : {}) } })
