// What a search holds beside the fields typed words are looked for in (Filters.h on the server): the filters and the lines that part
// them, the filters by a date, those the client offers by itself among them, and the conditions an app wrote for a filter of its own.
import { reachOf } from '@client/search/dates.js'
import { offersOf } from '@client/search/offers.js'
import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { namesAsked, written } from '@client/views/pyexpr.js'
import { walk } from '@client/views/xml.js'
import { isAbout, moved, newName } from './changes.js'
import { nodeAt, parentsOf, searchList } from './places.js'
import { homeOfNew, putIn, siteFor } from './placing.js'

// ---- lines between filters ----

export const isLine = (node) => node.tag === 'separator'
const isFilter = (node) => node.tag === 'filter' && searchList(node) === 'filter'

// The filters of a search and the lines between them, in their order. A line that stands among groupings parts no filters, and is left out.
export function filtersOn(arch) {
  const parents = parentsOf(arch)
  const isAmongFilters = (line) => parents.get(line)?.tag !== 'group' || parents.get(line).children.some(isFilter)
  return walk(arch, ['field']).filter((node) => isFilter(node) || (isLine(node) && isAmongFilters(node)))
}
// Whether a line parts nothing: it is the first or the last of them, or stands beside another one.
export function isIdle(arch, line) {
  const row = filtersOn(arch)
  const at = row.indexOf(line)
  return [row[at - 1], row[at + 1]].some((one) => !one || isLine(one))
}
// Takes the line that is picked behind all filters.
export function takeToEnd(screen) {
  const [line, last] = [screen.picked, screen.homeOf(filtersOn(screen.arch).at(-1))]
  screen.change((changes) => moved(changes, line, 'after', last))
}

// ---- filters by a date ----

const REACH = { months: [-2, 0], years: [-2, 0] } // what the client offers where nothing else is said

// What a filter by a date offers, in a few words: "this month, last month, quarters, years".
export function reachWords(attrs) {
  const { months, years } = reachOf(attrs)
  const isIn = (at) => months[0] <= at && at <= months[1]
  const named = [[0, t('this month')], [-1, t('last month')], [1, t('next month')]].filter(([at]) => isIn(at)).map(([, words]) => words)
  return [...named, t('quarters'), ...(years[0] <= years[1] ? [t('years')] : [])].join(', ')
}

// The days of these records a filter can go by: the server asks that they are kept in the database, as what can be sorted is.
export const daysOf = (fields) => Object.values(fields).filter((field) => ['date', 'datetime'].includes(field.type) && field.searchable && field.sortable).sort((one, other) => one.label.localeCompare(other.label))

// The days the client offers by itself, as the search names none: [{ field, label }]. `arch`: the search.
export const offeredByItself = (screen, arch) => offersOf({ fields: screen.fields, search: arch, list: screen.views?.list }).dates.filter((one) => one.name.startsWith('field:'))

// Puts a filter by this day there, which is picked; where there is one already, that one is. `keeps`: the days that were offered by
// themselves until now get filters of their own as well, in their order.
export function addDay(screen, day, keeps) {
  const asked = screen.wanted().find((one) => one.do === 'add' && one.new.date === day) // it may not be drawn yet
  const drawn = walk(screen.arch, ['field']).find((node) => node.tag === 'filter' && node.attrs.date === day)
  if (asked || drawn) {
    notify(t('There is a filter by this day already.'))
    Object.assign(screen, { picked: asked ? asked.what : screen.homeOf(drawn), tab: 'edit' })
    return
  }
  const kept = keeps ? offeredByItself(screen, screen.arch).map((one) => one.field) : []
  const made = (kept.includes(day) ? kept : [...kept, day]).map((date) => ({ tag: 'filter', name: newName(), date, ...REACH }))
  const site = siteFor(screen, made[0])
  screen.change((changes) => {
    const list = made.reduce((so, one, at) => putIn(so, one, at ? { where: 'after', at: homeOfNew(so, made[at - 1]) } : site, { string: screen.fields[one.date].label }), changes)
    screen.picked = homeOfNew(list, made.find((one) => one.date === day))
    return list
  })
  screen.tab = 'edit'
}

// What is said before publishing of the days that were offered by themselves and are not any more; `before`: what is published, as homes.
export function daysLost(screen, before) {
  const given = new Set(screen.homes.filter((one) => one.do === 'add' && one.new.date).map((one) => one.new.date))
  if (!given.size) {
    return []
  }
  const lost = offeredByItself(screen, screen.archOf(before)).filter((one) => !given.has(one.field))
  return lost.length ? [t('No filter by these days any more: {0}', lost.map((one) => one.label).join(', '))] : []
}

// ---- the rules an app gave a filter ----

// Whether a filter of an app's own finds records by conditions, and by no date: those can be written anew, as the server sees it.
const hasRules = (node) => isFilter(node) && Boolean(node.attrs.domain) && !node.attrs.date && Boolean(node.attrs.name)

// What the filter with this home finds: { conditions: null where they are no rules, as they name today or whoever looks; isChanged:
// whether that was said in Studio }. Null for what has no such rules to change.
export function rulesAt(screen, home) {
  const node = home && !home.added && screen.kind === 'search' ? nodeAt(screen.shipped, home) : null
  if (!node || !hasRules(node)) {
    return null
  }
  const change = screen.homes.find((one) => one.do === 'rules' && isAbout(one, home))
  if (change) {
    return { conditions: change.conditions, isChanged: true }
  }
  const { own, parent } = namesAsked(node.attrs.domain)
  const said = own.length || parent.length ? null : written(node.attrs.domain, {}, null)
  return { conditions: Array.isArray(said) && said.length ? said : null, isChanged: false }
}
