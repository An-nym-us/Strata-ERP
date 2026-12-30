// Two times beside each other, in a chart and in a pivot table: what the search field's date filter is on, and the time before it
// or a year earlier (search.js, compared()). `compared`: { field, now, then }, each time { label, domain, spans }.
import { or } from '../shared/domain.js'
import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { arranged, onlyThese, groupsOf, isDate, MOST } from './chart.js'
import { conditionOf, fillDates, groupOf, totalOf } from './measures.js'
import { readPivot } from './pivot.js'

const DAY = 86400000

// The first moment of the part of the calendar (`by`) that a moment is in, both in milliseconds on the person's clock.
function startOfPart(moment, by) {
  const at = new Date(moment)
  const [year, month] = [at.getUTCFullYear(), at.getUTCMonth()]
  switch (by) {
    case 'year':
      return Date.UTC(year, 0, 1)
    case 'quarter':
      return Date.UTC(year, 3 * Math.floor(month / 3), 1)
    case 'month':
      return Date.UTC(year, month, 1)
    case 'week':
      return moment - (((at.getUTCDay() + 6) % 7) * DAY)
    default:
      return moment // a time starts with a day
  }
}

// The groups by a date that the spans of a time run through, as the server names them, in order.
export function partsWithin(spans, { by, field }) {
  const name = (moment) => (field.type === 'datetime' ? new Date(moment).toISOString().slice(0, 19).replace('T', ' ') : new Date(moment).toISOString().slice(0, 10))
  const keys = spans.flatMap(({ start, stop }) => {
    const first = name(startOfPart(start, by))
    const last = name(startOfPart(stop - (by === 'hour' ? DAY / 24 : DAY), by))
    return first === last ? [first] : fillDates([first, last], by, Infinity)
  })
  return keys.filter((key, at) => keys.indexOf(key) === at)
}

// By how much `now` differs from `then`, in hundredths of it; null where there is nothing to measure it by.
export const changeOf = (now, then) => (then ? (100 * ((now || 0) - then)) / Math.abs(then) : null)
export const showChange = (change) => (change === null ? '' : `${change > 0 ? '+' : ''}${formatNumber(change, 1)}%`)

// The names one across a chart, with what each time has there: { xs, then: the values of the time compared with, cut }.
async function readAcross(ask, { field, now, then }, { x, order }, total) {
  const read = async (domain) => {
    const got = await ask({ domain, groupby: [x.text], aggregates: [total] })
    return new Map(got.groups.map((row) => [groupOf(row[0], x).key, { ...groupOf(row[0], x), total: row[1] || 0 }]))
  }
  if (isDate(x) && x.name === field) {
    // The first month of the one stands beside the first of the other, whatever they are called.
    const [found, before] = await Promise.all([read(now.domain), read(then.domain)])
    const [here, there] = [partsWithin(now.spans, x), partsWithin(then.spans, x)]
    const places = Array.from({ length: Math.max(here.length, there.length) }, (_, at) => at)
    const xs = places.map((at) => {
      const own = groupOf(here[at] === undefined ? there[at] : here[at], x)
      return { ...own, total: (found.get(here[at]) || { total: 0 }).total, domain: conditionOf(x, own.value), before: there[at] === undefined ? null : conditionOf(x, there[at]) }
    })
    return { xs, then: places.map((at) => (before.get(there[at]) || { total: 0 }).total), cut: '' }
  }
  const both = await groupsOf(ask, or(now.domain, then.domain), x, total, MOST)
  const only = both.cut ? onlyThese(x, both.groups) : []
  const [found, before] = await Promise.all([read([...now.domain, ...only]), read([...then.domain, ...only])])
  const totalIn = (groups, group) => (groups.get(group.key) || { total: 0 }).total
  const xs = arranged(both.groups.map((group) => ({ ...group, total: totalIn(found, group) })), x, order).map((group) => ({ ...group, domain: conditionOf(x, group.value), before: conditionOf(x, group.value) }))
  return { xs, then: xs.map((group) => totalIn(before, group)), cut: both.cut ? 'groups' : '' }
}

// A chart of the two times: readChart's answer, its two series being the times, the second marked `then`. What is grouped by
// after the first field is set aside: colours tell the times apart.
export async function readComparedChart(ask, compared, wanted) {
  const total = totalOf(wanted.measure)
  const { now, then } = compared
  const series = (one, key, values) => ({ key, label: one.label, values, domain: [], then: key === 'then' })
  if (!wanted.x) {
    const [here, there] = await Promise.all([now, then].map(async ({ domain }) => ((await ask({ domain, groupby: [], aggregates: [total] })).groups[0] || [0])[0] || 0))
    return { xs: [{ key: '', label: t('Total'), total: here, domain: [], before: [] }], series: [series(now, 'now', [here]), series(then, 'then', [there])], cut: '' }
  }
  const across = await readAcross(ask, compared, wanted, total)
  return { xs: across.xs, series: [series(now, 'now', across.xs.map((one) => one.total)), series(then, 'then', across.then)], cut: across.cut }
}
// How such a chart is drawn: two bars or lines side by side.
export const drawnCompared = (chart) => ({ ...chart, kind: chart.kind === 'pie' ? 'bar' : chart.kind, by: { name: '(time)', text: '', label: '' }, stacked: false, compared: true })

// A pivot table of the two times: the groups of both, `cells` of the time looked at and `before` of the one compared with.
export async function readComparedPivot(ask, { now, then }, pivot, opened) {
  const both = await readPivot(ask, or(now.domain, then.domain), pivot, opened)
  const open = new Map()
  const note = (node) => {
    open.set(node.key, node.open)
    node.children.forEach(note)
  }
  note(both.row)
  note(both.column)
  const [here, there] = await Promise.all([now, then].map(({ domain }) => readPivot(ask, domain, pivot, open)))
  return { ...both, cells: here.cells, before: there.cells, times: [now.label, then.label] }
}
