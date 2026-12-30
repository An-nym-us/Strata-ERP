// What a custom filter offers, asked of the server: every question about every field of every model, sent as the rules of the
// screen send it, and every way to group, none refused; and that a question about the name of what a field leads to finds what it says. Called by
// tools/journeys/journeys.mjs.
import { inTurn } from '../../client/src/shared/in-turn.js'

// Something to ask for, by what is typed for the question.
const TYPED = { 'text': 'Walk%_\\', 'number': '7', 'date': '2026-12-24', 'datetime': '2026-12-24T09:30', 'records': [1, 2], '': '' }
// What is asked with one question: each time that has a name, a value of its own, or the same at both ends.
function typedFor(operator, field, spans) {
  if (operator.value === 'span') {
    return spans.map((span) => span.value)
  }
  const one = operator.value === 'choices' ? (field.selection || []).slice(0, 1).map((choice) => choice.value) : TYPED[operator.value]
  return [operator.two ? { from: one, to: one } : one]
}

// The client's own code, which asks its browser for the language when it is loaded.
async function rulesOfTheClient() {
  if (!globalThis.localStorage) {
    Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
  }
  const [conditions, { nameFieldIn }, { partsOf }, { dated }] = await Promise.all([
    import('../../client/src/search/conditions.js'), import('../../client/src/shared/exchange.js'), import('../../client/src/charts/measures.js'), import('../../client/src/shared/domain.js'),
  ])
  return { ...conditions, nameFieldIn, partsOf, dated }
}

// Every way the search panel offers to group the records of a model by.
async function askEveryGrouping({ page, boss, ask }, model, fields) {
  const { groupableFields, partsOf, textOfGrouping } = await rulesOfTheClient()
  const byName = Object.fromEntries(fields.map((field) => [field.name, field]))
  const ways = groupableFields(byName).flatMap((field) => (partsOf(field).length ? partsOf(field) : ['']).map((by) => textOfGrouping({ field: field.name, by })))
  if (!ways.length) {
    page.wrong(`there is no way to group the records of ${model}`)
  }
  await inTurn(ways, (way) => ask(boss, `/models/${model}/read_group`, { groupby: [way], aggregates: ['__count'], limit: 2 }).catch((error) => page.wrong(`"${way}" of ${model} is offered to group by and refused: ${error.message}`)))
}

export async function askEveryQuestion({ page, boss, ask }) {
  page.at('every question of a custom filter')
  const { dated, domainOf, nameFieldIn, offeredFor, operatorsFor, searchableFields, spansOffered } = await rulesOfTheClient()
  const models = new Map(await inTurn(await ask(boss, '/models'), async ({ model }) => [model, await ask(boss, `/models/${model}`)]))
  const kinds = new Set()
  const search = (model, { rules, field }) => ask(boss, `/models/${model}/search`, { domain: dated(domainOf({ mode: 'any', rules }, [field]), { [field.name]: field }), fields: ['id'], limit: 1 })
  // All that is offered about a field in one search, as any of its rules; what is refused is then looked for among them.
  const askAbout = async (model, field) => {
    const nameField = models.has(field.model) ? nameFieldIn(models.get(field.model)) : ''
    // "matches" leads to rules about those records: one that all of them meet.
    const below = { group: { mode: 'all', rules: [{ field: 'id', at: 2, value: '0' }] }, fieldsBelow: [{ name: 'id', type: 'integer' }] }
    const offered = offeredFor({ nameField }, field)
    const rules = offered.flatMap(({ at }) => typedFor(operatorsFor(field)[at], field, spansOffered()).map((value) => ({ field: field.name, at, value, nameField, ...below })))
    offered.forEach(({ label }) => kinds.add(`${field.type} ${label}`))
    await search(model, { rules, field }).catch(() => inTurn(rules, (rule) => search(model, { rules: [rule], field }).catch((error) => page.wrong(`"${field.label} ${operatorsFor(field)[rule.at].label()}" of ${model} is refused: ${error.message}`))))
  }
  await inTurn(models, async ([model, { fields, abstract }]) => {
    // Nobody filters what holds no records, or records they may not read.
    const isRead = !abstract && (await ask(boss, `/models/${model}/count`, {}).then(() => true, (error) => (/AccessError/u.test(error.message) ? false : Promise.reject(error))))
    if (isRead) {
      await inTurn(searchableFields(fields), (field) => askAbout(model, field))
    }
  })
  await inTurn(['sale.order', 'project.task', 'res.partner'], (model) => askEveryGrouping({ page, boss, ask }, model, models.get(model).fields))
  if (kinds.size < 50) {
    page.wrong(`only ${kinds.size} kinds of questions were asked: ${[...kinds].join(', ')}`)
  }
}

export async function findByLinkedName({ page, boss, ask }) {
  page.at('text in the name of what a field leads to')
  const { domainOf, nameFieldIn } = await rulesOfTheClient()
  const make = async (values) => (await ask(boss, '/models/res.partner/create', { values })).id
  const over = await make({ name: 'Filter Hall' })
  const under = await make({ name: 'Filter Under', parent_id: over })
  const alone = await make({ name: 'Filter Alone' })
  const { fields, ...partner } = await ask(boss, '/models/res.partner')
  const parent = fields.find((field) => field.name === 'parent_id')
  const found = async (at, value) => {
    const rule = { field: 'parent_id', at, value, nameField: nameFieldIn({ ...partner, fields }) }
    const { records } = await ask(boss, '/models/res.partner/search', { domain: ['&', ['id', 'in', [over, under, alone]], ...domainOf({ mode: 'all', rules: [rule] }, [parent])], fields: ['id'], order: 'id' })
    return records.map((one) => one.id).join()
  }
  const said = [await found(0, 'hall'), await found(0, 'nowhere'), await found(1, 'hall'), await found(1, 'nowhere')]
  // "Does not contain" finds what leads to no record too: it has no name with that text in it.
  const meant = [`${under}`, '', `${over},${alone}`, `${over},${under},${alone}`]
  if (said.join(';') !== meant.join(';')) {
    page.wrong(`contacts by the name of the one over them: found ${said.join('; ')}, not ${meant.join('; ')}`)
  }
}
