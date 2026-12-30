// What is read to show a document with one record: its lines, the names of what it links to, whether the conditions of its parts hold,
// and the company and the contact at its head. All of it is asked as the person who arranges, by the ordinary ways: what they may not see
// is not told, and the document shows it as if it were empty.
import { isMany } from '@client/shared/format.js'
import { walk } from '@client/views/xml.js'
import { isTable } from './places.js'
import { rulesOf } from './paper.js'

const LINES_SHOWN = 12
const COMPANY = ['name', 'street', 'street2', 'zip', 'city', 'country_id', 'phone', 'email', 'vat', 'logo', 'report_look', 'primary_color', 'secondary_color', 'font', 'paper_format', 'paper_width', 'paper_height', 'report_header', 'report_footer']
const CONTACT = ['name', 'parent_id', 'street', 'street2', 'zip', 'city', 'country_id']

// `ask`: (model, action, body) -> the server's answer; `fieldsOf`: (model) -> its fields. What was asked once is not asked again, until
// another reader is made.
export function sheetReader(ask, fieldsOf) {
  const answers = new Map()
  // What is refused is not there for this person.
  const once = (otherwise, ...asked) => {
    const key = JSON.stringify(asked)
    answers.set(key, answers.get(key) || ask(...asked).catch(() => otherwise))
    return answers.get(key)
  }
  const namesFor = async (model, wanted) => {
    const all = await fieldsOf(model).catch(() => [])
    return { fields: Object.fromEntries(all.map((field) => [field.name, field])), names: all.filter((field) => (wanted ? wanted.includes(field.name) : field.type !== 'binary')).map((field) => field.name) }
  }
  const read = async (model, id, wanted) => (id ? (await once({ records: [] }, model, 'read', { ids: [id], fields: (await namesFor(model, wanted)).names })).records[0] || {} : {})

  async function linesOf(model, ids) {
    const { fields, names } = await namesFor(model)
    const { records } = ids.length ? await once({ records: [] }, model, 'read', { ids: ids.slice(0, LINES_SHOWN), fields: names }) : { records: [] }
    return { fields, rows: records, more: Math.max(0, ids.length - LINES_SHOWN) }
  }
  async function namesOf(links) {
    const wanted = {} // model -> its records
    for (const { model, ids } of links) {
      wanted[model] = [...new Set([...(wanted[model] || []), ...ids])]
    }
    const got = await Promise.all(Object.entries(wanted).map(async ([model, ids]) => [model, Object.fromEntries((await once({ result: [] }, model, 'name_search', { name: '', domain: [['id', 'in', ids]], limit: 0 })).result)]))
    return Object.fromEntries(got)
  }
  async function keptOf(arch, model, id) {
    const asked = id ? [...new Set(walk(arch).map((node) => node.attrs.domain).filter(Boolean))] : []
    const holds = async (domain) => (await once({ count: null }, model, 'count', { domain: [['id', '=', id], ...rulesOf({ attrs: { domain } })] })).count
    return new Map((await Promise.all(asked.map(async (domain) => [domain, await holds(domain)]))).map(([domain, count]) => [domain, count === null || count > 0]))
  }
  const linksIn = (nodes, fields, rows) => nodes.map((node) => fields[node.attrs.name]).filter((field) => field && isMany(field) && !field.file).map((field) => ({ model: field.model, ids: rows.flatMap((row) => row[field.name] || []) })).filter(({ ids }) => ids.length)

  return {
    // `archs`: the document as it is drawn, and as its app ships it: a table that was taken off is still spoken of. `record`:
    // { id, values }, 0 and nothing where there is none.
    async read(archs, model, fields, { id, values }) {
      const [arch] = archs
      const tables = archs.flatMap((one) => walk(one)).filter((node) => isTable(node) && fields[node.attrs.name] && isMany(fields[node.attrs.name]))
      const lines = Object.fromEntries(await Promise.all(tables.map(async ({ attrs: { name } }) => [name, await linesOf(fields[name].model, values[name] || [])])))
      const own = walk(arch, ['list']).filter((node) => node.tag === 'field' && !isTable(node))
      const links = [...linksIn(own, fields, [values]), ...tables.flatMap((table) => linksIn(walk(table), lines[table.attrs.name].fields, lines[table.attrs.name].rows))]
      const [names, kept] = await Promise.all([namesOf(links), keptOf(arch, model, id)])
      return { values, lines, names, kept }
    },
    // The head of the page: { company: its values, addressee: lines }. `usual`: the company the person works in.
    async around(arch, { values }, usual) {
      const [company, contact] = await Promise.all([read('res.company', values.company_id?.id || usual, COMPANY), read('res.partner', values[arch.attrs.address]?.id, CONTACT)])
      const above = await read('res.partner', contact.parent_id?.id, CONTACT)
      const at = contact.street || contact.city ? contact : above // somebody at a company is written to there
      const isAbroad = at.country_id && at.country_id.id !== company.country_id?.id
      const lines = [contact.name, above.name, at.street, at.street2, [at.zip, at.city].filter(Boolean).join(' '), isAbroad && at.country_id.name]
      return { company, addressee: lines.filter(Boolean) }
    },
  }
}
