// What a screen shows only when it is opened, as rules for a tile that is made from it: the filters its action has on at first
// (search_default_... in its context, as startOf in the client's search.js reads them). What hangs on who looks is no rule, as a tile
// has the same ones for everybody; it is named instead.
import { dateDomain, startDates } from '@client/search/dates.js'
import { offersOf, readWords, wordGroups } from '@client/search/offers.js'
import { and, or } from '@client/shared/domain.js'
import { loadAction, loadActionViews } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { written } from '@client/views/pyexpr.js'
import { findAll } from '@client/views/xml.js'
import { MOST_RULES, areRules, rulesOf } from './choices.js'

const BEGINS = 'search_default_'

// What an action has on at first, [[name, value, whether it is the same for everybody], ...].
function switchedOn({ context, context_text: text }) {
  const [one, other] = context ? [context, context] : [1, 2].map((id) => written(text, { uid: id, active_id: id, active_ids: [id], context: {} }, {}))
  return Object.entries(one).filter(([key, value]) => key.startsWith(BEGINS) && value).map(([key, value]) => [key.slice(BEGINS.length), value, JSON.stringify(value) === JSON.stringify(other[key])])
}

// One of them as { set: any of a set is enough, label, domain: null where a tile cannot have it }; nothing for one that only groups.
function filterFor([name, value, isFixed], { parts, fields, plain }) {
  const own = parts.filters.find((filter) => filter.name === name)
  if (own) {
    return [{ ...own, domain: plain.has(name) ? own.domain : null }]
  }
  const dates = parts.dates.find((filter) => filter.name === name)
  if (dates) {
    return [{ set: `date ${name}`, label: dates.label, domain: dateDomain(dates.field, startDates(value, dates.attrs.default_period)) }]
  }
  if (parts.groups.some((group) => group.name === name)) {
    return []
  }
  const word = Number.isInteger(value) ? { f: name, id: value } : { f: name, v: value }
  return wordGroups(readWords(JSON.stringify([word]), parts, fields), parts, fields, {}).map(({ label, domain }) => ({ set: `word ${name}`, label, domain: isFixed ? domain : null }))
}

// The rules a tile takes over from a screen: { rules, left: what the screen shows only besides, by the names of its filters }.
// `action`: as the client knows it.
export async function rulesAtStart(action) {
  const begun = { rules: rulesOf(action) || [], left: [] }
  const on = switchedOn(action)
  if (!on.length) {
    return begun
  }
  const screens = await loadActionViews(action)
  const conditional = screens.search ? findAll(screens.search, 'filter') : []
  const plain = new Set(conditional.filter((node) => node.attrs['domain-json']).map((node) => node.attrs.name)) // the server says so of a condition that names nobody
  const about = { parts: offersOf(screens, { uid: 0, active_id: 0, active_ids: [], context: {} }), fields: screens.fields, plain }
  const filters = on.flatMap((one) => filterFor(one, about)).filter(({ domain }) => !domain || domain.length)
  const sets = [...new Set(filters.map(({ set }) => set))].map((set) => filters.filter((filter) => filter.set === set))
  return sets.reduce(({ rules, left }, together) => {
    const own = together.every((filter) => areRules(filter.domain)) ? or(...together.map((filter) => filter.domain)) : null
    const all = and(rules, own)
    return own && all.length <= MOST_RULES ? { rules: all, left } : { rules, left: [...left, together.map((filter) => filter.label).join(` ${t('or')} `)] }
  }, begun)
}

// What a screen, by the number of its action, shows only and a tile made from it does not know.
export const leftAtStart = async (id) => (await rulesAtStart(await loadAction(id))).left
