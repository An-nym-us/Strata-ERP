// What is read to show a document with one record: its lines, the names of what it links to, whether the conditions of its parts hold,
// and the company and the contact at its head. All of it is asked as the person who arranges, by the ordinary ways: what they may not see
// is not told, and the document shows it as if it were empty. And how large the sheets are, of paper and of labels.
import { isMany } from '@client/shared/format.js'
import { walk } from '@client/views/xml.js'
import { isTable } from './places.js'
import { isPath, rulesOf } from './paper.js'

const LINES_SHOWN = 12
const COMPANY = ['name', 'street', 'street2', 'zip', 'city', 'country_id', 'phone', 'email', 'vat', 'logo', 'report_look', 'primary_color', 'secondary_color', 'font', 'paper_format', 'paper_width', 'paper_height', 'report_header', 'report_footer']
const CONTACT = ['name', 'parent_id', 'street', 'street2', 'zip', 'city', 'country_id']

// A sheet of labels: what stays free of it is in millimetres, what stands on one label in points. `share`: of the label's height.
export const LABEL = { // as src/documents/Labels.cpp has it
  points: 72 / 25.4, // in a millimetre
  mostAcross: 10,
  mostDown: 40,
  leastRoll: 10,
  mostRoll: 1200,
  sheetTop: 14,
  sheetSide: 3,
  beside: 5,
  above: 3,
  below: 2,
  letters: { share: 0.075, least: 6, most: 10 },
  title: { more: 1, highFrom: 75, lines: 2 }, // larger by so much; of so many lines on a label that is as high
  large: 2.5,
  words: { highFrom: 130, lines: 4 },
  step: 1.25, // from line to line, in sizes of its letters; `needs`: what has to be free for one more
  needs: 1.4,
  code: { share: 0.28, least: 14, most: 50 },
  codeAbove: 0.025,
  line: 2, // free above it and below it
  leastWide: 15, // millimetres, of one label on a roll: as apps/studio/LabelSheets.cpp has it
  leastHigh: 8,
}

const SIZES = { a4: [210, 297], letter: [215.9, 279.4], legal: [215.9, 355.6], a5: [148, 210] } // millimetres
const PAIR = /^\d{1,4}x\d{1,4}$/u
// Two whole numbers written as one, "210x297": millimetres, or how many labels stand beside and below each other. Null for anything else.
export const pairIn = (written) => (PAIR.test(written || '') ? written.split('x').map(Number) : null)

// The paper a company prints on: { sides, isKnown }. The usual one of a country is for the server to know: it is drawn as A4.
export function usualPaper({ paper_format: format, paper_width: wide, paper_height: high }) {
  const isOwn = format === 'custom' && wide > 0 && high > 0
  return { sides: isOwn ? [wide, high] : SIZES[format] || SIZES.a4, isKnown: isOwn || format in SIZES }
}

// How a sheet of labels is divided, by the attributes of its view: { across, down, isRoll, sides: of the sheet, edges: what stays free above
// and beside, wide, high: of one label }, all in millimetres. Null for a letter. `usual`: the two sides of the company's paper.
export function labelSheet({ labels, paper }, usual) {
  const count = pairIn(labels)
  if (!count) {
    return null
  }
  const [[across, down], roll] = [count, pairIn(paper)]
  const [sides, edges] = roll ? [roll, [0, 0]] : [usual, [LABEL.sheetTop, LABEL.sheetSide]]
  return { across, down, isRoll: Boolean(roll), sides, edges, wide: (sides[0] - (2 * edges[1])) / across, high: (sides[1] - (2 * edges[0])) / down }
}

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

  // What a path through links leads to from each of these records: { field, values }, nothing where this person may not see a step of it.
  async function along(fields, rows, path) {
    const [first, ...rest] = path.split('.')
    const field = fields[first]
    if (!field || !rest.length || field.type !== 'many2one') {
      return rest.length ? { field: null, values: [] } : { field, values: rows.map((row) => row[first]) }
    }
    const linked = await namesFor(field.model, [rest[0]])
    const ids = [...new Set(rows.map((row) => row[first]?.id).filter(Boolean))]
    const { records } = ids.length && linked.names.length ? await once({ records: [] }, field.model, 'read', { ids, fields: linked.names }) : { records: [] }
    return along(linked.fields, rows.map((row) => records.find((one) => one.id === row[first]?.id) || {}), rest.join('.'))
  }
  // The records with what these elements show of linked ones, by the paths, and the fields that is: { rows, linked }.
  async function withLinked(nodes, fields, rows) {
    const paths = [...new Set(nodes.map((node) => node.attrs.name).filter((name) => name && isPath(name)))]
    const found = await Promise.all(paths.map(async (path) => [path, await along(fields, rows, path)]))
    const known = found.filter(([, { field }]) => field)
    return { rows: rows.map((row, nth) => ({ ...row, ...Object.fromEntries(known.map(([path, { values }]) => [path, values[nth]])) })), linked: Object.fromEntries(known.map(([path, { field }]) => [path, field])) }
  }

  async function linesOf(model, ids, columns) {
    const { fields, names } = await namesFor(model)
    const { records } = ids.length ? await once({ records: [] }, model, 'read', { ids: ids.slice(0, LINES_SHOWN), fields: names }) : { records: [] }
    return { fields, ...(await withLinked(columns, fields, records)), more: Math.max(0, ids.length - LINES_SHOWN) }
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
  const linksIn = (nodes, fields, rows) => nodes.map((node) => [node.attrs.name, fields[node.attrs.name]]).filter(([, field]) => field && isMany(field) && !field.file).map(([name, field]) => ({ model: field.model, ids: rows.flatMap((row) => row[name] || []) })).filter(({ ids }) => ids.length)

  return {
    // `archs`: the document as it is drawn, and as its app ships it: a table that was taken off is still spoken of. `record`:
    // { id, values }, 0 and nothing where there is none. Gives with the values those of linked records, by their paths, and as `linked` the
    // fields that is; the same for the lines of each table.
    async read(archs, model, fields, { id, values: kept }) {
      const [arch] = archs
      const ownIn = (one) => walk(one, ['list']).filter((node) => node.tag === 'field' && !isTable(node))
      const tables = archs.flatMap((one) => walk(one)).filter((node) => isTable(node) && fields[node.attrs.name] && isMany(fields[node.attrs.name]))
      const columnsOf = (name) => tables.filter((table) => table.attrs.name === name).flatMap((table) => walk(table))
      const [{ rows: [values], linked }, lines] = await Promise.all([
        withLinked(archs.flatMap(ownIn), fields, [kept]),
        Promise.all([...new Set(tables.map((table) => table.attrs.name))].map(async (name) => [name, await linesOf(fields[name].model, kept[name] || [], columnsOf(name))])).then(Object.fromEntries),
      ])
      const linesIn = (table) => lines[table.attrs.name]
      const links = [...linksIn(ownIn(arch), { ...fields, ...linked }, [values]), ...tables.flatMap((table) => linksIn(walk(table), { ...linesIn(table).fields, ...linesIn(table).linked }, linesIn(table).rows))]
      const [names, holds] = await Promise.all([namesOf(links), keptOf(arch, model, id)])
      return { values, linked, lines, names, kept: holds }
    },
    // The head of the page: { company: its values, addressee: lines }. `usual`: the company the person works in; `chosen`: the one they want
    // to see it with, 0 for that of the record.
    async around(arch, { values }, usual, chosen) {
      const [company, contact] = await Promise.all([read('res.company', chosen || values.company_id?.id || usual, COMPANY), read('res.partner', values[arch.attrs.address]?.id, CONTACT)])
      const above = await read('res.partner', contact.parent_id?.id, CONTACT)
      const at = contact.street || contact.city ? contact : above // somebody at a company is written to there
      const isAbroad = at.country_id && at.country_id.id !== company.country_id?.id
      const lines = [contact.name, above.name, at.street, at.street2, [at.zip, at.city].filter(Boolean).join(' '), isAbroad && at.country_id.name]
      return { company, addressee: lines.filter(Boolean) }
    },
  }
}
