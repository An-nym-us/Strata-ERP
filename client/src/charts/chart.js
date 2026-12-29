// What a chart works out with no screen: what it asks the server for, the bars and colours that
// come of the answers, and how all of it is written in the address.
import { and, or, single } from '../shared/domain.js'
import { COUNT, conditionOf, dimensionFrom, fillDates, groupOf, totalOf } from './measures.js'
import { t } from '../shared/texts.js'

export const MOST = 50 // bars for something other than dates; the rest are added up in one
const MOST_DATES = 1000
export const SERIES = 8 // colours there are to tell series apart by
export const OTHERS = '\u2026others' // the key of what was added up; no group's own key starts so
const KINDS = ['bar', 'line', 'pie']

// The chart an address asks for, "bar,amount_total,date_order:month,partner_id,stacked,desc",
// or else the one the view describes. `chosen`: the groupings of the search panel, which come first.
export function chartFrom(text, parts, fields, measures, chosen = []) {
  const said = String(text || '').split(',')
  const own = text ? said.slice(2, 4) : parts.groups.map((group) => group.text)
  const groups = [...chosen, ...own].map((one) => dimensionFrom(one, fields)).filter(Boolean)
  const different = groups.filter((one, at) => groups.findIndex((other) => other.name === one.name) === at)
  const has = (name) => measures.some((measure) => measure.name === name)
  const kind = text ? said[0] : parts.attrs.type
  const first = parts.measures.find(has) || COUNT
  const order = (text ? said[5] : String(parts.attrs.order || '').toLowerCase()) || ''
  return {
    kind: KINDS.includes(kind) ? kind : 'bar',
    measure: measures.find((measure) => measure.name === (text && has(said[1]) ? said[1] : first)),
    x: different[0] || null,
    by: different[1] || null,
    stacked: text ? said[4] === 'stacked' : !['0', 'false', 'False'].includes(parts.attrs.stacked),
    order: ['asc', 'desc'].includes(order) ? order : '',
  }
}
export function chartText(chart) {
  return [chart.kind, chart.measure.name, chart.x ? chart.x.text : '', chart.by ? chart.by.text : '', chart.stacked ? 'stacked' : '', chart.order].join(',')
}

export const isDate = (dimension) => Boolean(dimension.by)
const many = (dimension) => dimension.field.type === 'many2many'

// The conditions for what was left out of `shown` groups: none of them. Without a value is said
// apart, because to a database nothing is neither this nor another.
function outside(dimension, shown) {
  const without = ['!', ...single(or(...shown.map((group) => conditionOf(dimension, group.value))))]
  return shown.some((group) => group.value === null) ? without : or(without, conditionOf(dimension, null))
}

// The groups of one grouping that a chart shows, the largest of them, and whether there were more.
export async function groupsOf(ask, domain, dimension, total, most) {
  const dates = isDate(dimension)
  const limit = dates ? MOST_DATES : most
  const got = await ask({ domain, groupby: [dimension.text], aggregates: [total], order: `${dates ? dimension.text : total} desc`, limit: limit + 1 })
  const groups = got.groups.map((row) => ({ ...groupOf(row[0], dimension), total: row[1] || 0 }))
  return { groups: groups.slice(0, limit), cut: groups.length > limit }
}

// The conditions that leave only these groups of a grouping.
export const onlyThese = (dimension, groups) => or(...groups.map((group) => conditionOf(dimension, group.value)))

// In the order a person expects: dates one after the other, choices as the field lists them,
// numbers by size, anything else the largest first. What has no value comes last.
export function arranged(groups, dimension, order) {
  const choices = (dimension.field.selection || []).map((choice) => choice.value)
  const place = (group) => (choices.length ? choices.indexOf(group.value) : group.value)
  const natural = isDate(dimension) || choices.length || ['integer', 'boolean'].includes(dimension.field.type)
  const sorted = [...groups].sort((one, other) => {
    if (order) {
      return order === 'asc' ? one.total - other.total : other.total - one.total
    }
    if ((one.value === null) !== (other.value === null)) {
      return one.value === null ? 1 : -1
    }
    return natural ? (place(one) > place(other) ? 1 : place(one) < place(other) ? -1 : 0) : other.total - one.total
  })
  return sorted
}

const sumOver = (cells, groups, key) => groups.reduce((sum, group) => sum + (cells.get(JSON.stringify([group.key, key])) || 0), 0)
// Reads a chart's numbers. `ask` is the server's read_group for the model. The answer:
// { xs: [{ key, label, total, domain }], series: [{ key, label, values, domain }], cut: 'dates' |
// 'groups' | '' } where a group without a domain cannot be opened. However many groups there are,
// only those shown are asked for, and what is left of the whole is one more bar, "Others".
export async function readChart(ask, domain, { x, by, measure, order }) {
  const total = totalOf(measure)
  const whole = async () => ((await ask({ domain, groupby: [], aggregates: [total] })).groups[0] || [0])[0] || 0
  if (!x) {
    const all = await whole()
    return { xs: [{ key: '', label: t('Total'), total: all, domain: [] }], series: [{ key: '', label: measure.label, values: [all], domain: [] }], cut: '' }
  }
  const [across, stacks] = await Promise.all([groupsOf(ask, domain, x, total, MOST), by ? groupsOf(ask, domain, by, total, SERIES) : null])
  let cut = across.cut ? (isDate(x) ? 'dates' : many(x) ? 'groups' : '') : ''
  const xs = arranged(across.groups, x, order).map((group) => ({ ...group, domain: conditionOf(x, group.value) }))
  if (isDate(x) && !order) {
    const dated = new Map(xs.filter((group) => group.value !== null).map((group) => [group.key, group]))
    const filled = fillDates([...dated.keys()], x.by).map((key) => dated.get(key) || { ...groupOf(key, x), total: 0, domain: conditionOf(x, key) })
    xs.splice(0, xs.length, ...filled, ...xs.filter((group) => group.value === null))
  }
  if (across.cut && !isDate(x) && !many(x)) {
    const rest = (await whole()) - xs.reduce((sum, group) => sum + group.total, 0)
    xs.push({ key: OTHERS, label: t('Others'), total: rest, domain: outside(x, across.groups) })
  }
  if (!by) {
    return { xs, series: [{ key: '', label: measure.label, values: xs.map((group) => group.total), domain: [] }], cut }
  }
  // A date has no largest: the latest of them stay.
  const shown = isDate(by) ? stacks.groups.slice(0, SERIES) : stacks.groups
  const left = stacks.cut || shown.length < stacks.groups.length
  const within = and(across.cut ? onlyThese(x, across.groups) : [], left ? onlyThese(by, shown) : [])
  const crossed = await ask({ domain: and(domain, within), groupby: [x.text, by.text], aggregates: [total] })
  const cells = new Map(crossed.groups.map((row) => [JSON.stringify([groupOf(row[0], x).key, groupOf(row[1], by).key]), row[2] || 0]))
  const series = arranged(shown, by, '').map((group) => ({
    key: group.key,
    label: group.label,
    domain: conditionOf(by, group.value),
    values: xs.map((one) => (one.key === OTHERS ? group.total - sumOver(cells, across.groups, group.key) : cells.get(JSON.stringify([one.key, group.key])) || 0)),
  }))
  if (left && many(by)) {
    cut ||= 'groups' // a record counts for each it is linked to, so there is no rest to work out
  } else if (left) {
    series.push({ key: OTHERS, label: t('Others'), domain: outside(by, shown), values: xs.map((one, at) => one.total - series.reduce((sum, group) => sum + group.values[at], 0)) })
  }
  return { xs, series, cut }
}

// ---- colours ------------------------------------------------------------------------------

// Which of the colours each key has. A key keeps the colour it was first drawn with in that
// `place` (a model's field), so that a filter that leaves some out does not repaint the others;
// only where two on screen would be the same does the later one take a free one.
const given = new Map()
export function coloursOf(place, keys) {
  if (!given.has(place)) {
    given.set(place, new Map())
  }
  const known = given.get(place)
  const taken = new Set()
  const out = keys.map((key) => {
    const had = known.get(key)
    if (key === OTHERS || had === undefined || taken.has(had)) {
      return null
    }
    taken.add(had)
    return had
  })
  return keys.map((key, at) => {
    if (key === OTHERS) {
      return -1
    }
    if (out[at] === null) {
      const before = new Set(known.values())
      const free = Array.from({ length: SERIES }, (_, slot) => slot).filter((slot) => !taken.has(slot))
      out[at] = free.find((slot) => !before.has(slot)) ?? free[0] ?? -1
      taken.add(out[at])
      known.set(key, out[at])
    }
    return out[at]
  })
}

// A pie has a slice for each of the largest and one for all the rest.
export function slicesOf(xs) {
  const most = SERIES
  const rest = xs.filter((one) => one.key === OTHERS)
  const largest = xs.filter((one) => one.key !== OTHERS && one.total > 0).sort((one, other) => other.total - one.total)
  const small = [...largest.slice(most), ...rest]
  const slices = largest.slice(0, most)
  const left = small.reduce((sum, one) => sum + one.total, 0)
  return left > 0 ? [...slices, { key: OTHERS, label: t('Others'), total: left, domain: small.length === 1 ? small[0].domain : or(...small.map((one) => one.domain)) }] : slices
}
