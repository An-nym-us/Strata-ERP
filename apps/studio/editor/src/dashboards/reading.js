// What each kind of tile asks the server for, and what is made of the answers. A tile is asked for by the browser of whoever looks
// at it, as any list or chart is: the server answers with that person's rights, and nothing here knows of anybody else's.
import { OTHERS, SERIES, readChart } from '@client/charts/chart.js'
import { COUNT, dimensionFrom, groupOf } from '@client/charts/measures.js'
import { and, dated } from '@client/shared/domain.js'
import { t } from '@client/shared/texts.js'
import { hashOf, routeOf } from '@client/shared/trail.js'
import { firstMenuOf } from '@client/shared/store.js'
import { conditionsOf } from './chosen.js'
import { ANY, between, comparedWith, periodDomain } from './periods.js'

export const LISTED = 5 // records a list shows where nothing else is said
const MOST_AT_ONCE = 4 // questions of all tiles of a page that are on their way together: a page of charts must not keep others waiting

// Runs what it is given, never more than `most` together; the rest in the order it came.
export function together(most) {
  let running = 0
  const waiting = []
  return async (work) => {
    if (running < most) {
      running += 1
    } else {
      await new Promise((go) => {
        waiting.push(go)
      })
    }
    try {
      return await work()
    } finally {
      if (waiting.length) {
        waiting.shift()() // in the place of this one
      } else {
        running -= 1
      }
    }
  }
}
export const fewAtOnce = together(MOST_AT_ONCE)

// The time a tile is about, { field, value }, or null: one picked for its own date, else its own period, else another that was picked; and
// "at any time" only where there is no real one. `times`: those that were picked.
function timeOf(tile, times) {
  const own = times.filter((one) => one.field === tile.date)
  const period = tile.period && !own.length ? [{ kind: 'date', field: tile.date, value: tile.period }] : []
  const inOrder = [...own, ...period, ...times]
  return inOrder.find((one) => one.value !== ANY) || inOrder[0] || null
}

// Which records a tile is about: { time: the one it is about (timeOf), isCut: whether another time was picked of the same date, so that
// no other time can be put in the place of this one, during(conditions): the same records with these in place of that time, domain }.
// `fields`: those of its model, by their names. Its rules count whatever a reader picked (partFor in chosen.js), and its own period unless
// they picked another time of the same field. Rules can name a day in words, "the last 7 days".
export function questionOf(tile, fields, today, picked = []) {
  const time = timeOf(tile, picked.filter((one) => one.kind === 'date'))
  const others = picked.filter((one) => one !== time)
  const conditions = others.map((one) => conditionsOf(one, fields, today))
  const during = (own) => and(dated(tile.rules || [], fields), own, ...conditions)
  const isCut = others.some((one) => one.kind === 'date' && one.field === time.field && one.value !== ANY)
  return { time, isCut, during, domain: during(time ? periodDomain(fields[time.field], time.value, today) : []) }
}

// What is measured, as charts know it: how many there are, or a number that is added up in some way.
export function measureOf(tile, fields) {
  if (!tile.measure) {
    return { name: COUNT, label: t('How many'), field: null }
  }
  const field = fields[tile.measure]
  if (!field) {
    throw new Error(t('Could not be read.'))
  }
  return { name: tile.measure, label: field.label, field }
}
const isAddedUp = (tile) => !tile.measure || !tile.how || tile.how === 'sum'
const totalOf = (tile) => (tile.measure ? `${tile.measure}:${tile.how || 'sum'}` : COUNT)

// One place of a chart: what it is grouped by, and the group of each.
const placeOf = (dimensions, keys) => JSON.stringify([dimensions.map((one) => one.text), keys])

// Charts ask for sums. The same question for an average, the least or the most is the same one with another word. `told` is filled
// with the places the server said a number for.
function askingFor(tile, dimensions, ask, told) {
  const said = (text) => text.replace(`${tile.measure}:sum`, totalOf(tile))
  return async (body) => {
    const answer = await ask({ ...body, aggregates: body.aggregates.map(said), ...(body.order ? { order: said(body.order) } : {}) })
    const asked = dimensions.filter((one) => body.groupby.includes(one.text))
    for (const row of answer.groups.filter((one) => one[asked.length] !== null)) {
      told.add(placeOf(asked, asked.map((one, at) => groupOf(row[at], one).key)))
    }
    return answer
  }
}

// { value, measure, time: the one it is about, compared: { was, now, words } or null }. `now` is another number than `value` where the time
// is still running: then both are of as many days.
async function readNumber(ask, tile, fields, { time, isCut, during, domain }, today) {
  const measure = measureOf(tile, fields)
  const read = async (records) => {
    const { groups } = await ask('read_group', { domain: records, groupby: [], aggregates: [totalOf(tile)] })
    const value = groups[0] ? groups[0][0] : null
    return value === null && isAddedUp(tile) ? 0 : value
  }
  const other = tile.against && time && !isCut ? comparedWith(time.value, tile.against, today) : null
  const readDuring = (ends) => read(during(between(fields[time.field], ends)))
  const [value, was, soFar] = await Promise.all([read(domain), other && readDuring(other.ends), other?.soFar && readDuring(other.soFar)])
  return { value, measure, time: time ? time.value : '', compared: other && { was, now: other.soFar ? soFar : value, words: other.words } }
}

// A chart counts what is not there as 0, which is right for a sum. A month without orders has no average, though, and no smallest one:
// there it says nothing (null), and a line has a gap.
function withGaps({ xs, series, cut }, dimensions, told) {
  const [x] = dimensions
  const isTold = (...keys) => told.has(placeOf(dimensions, keys.slice(0, dimensions.length)))
  return {
    xs: xs.map((one) => (told.has(placeOf([x], [one.key])) ? one : { ...one, total: null })),
    series: series.map((one) => ({ ...one, values: one.values.map((value, at) => (isTold(xs[at].key, one.key) ? value : null)) })),
    cut,
  }
}

// "Others" is what is left of a sum. Averages leave nothing over, so there the largest stand alone; and a pie, which would put all
// the small ones together, is given no more than it has colours for.
function withoutRest({ xs, series, cut }, isPie) {
  const largest = [...xs].filter((one) => one.key !== OTHERS).sort((one, other) => other.total - one.total)
  const kept = new Set((isPie ? largest.slice(0, SERIES) : largest).map((one) => one.key))
  const alone = series.filter((one) => one.key !== OTHERS)
  const isWhole = largest.length === xs.length && alone.length === series.length && largest.every((one) => kept.has(one.key) || one.total === null)
  return {
    xs: xs.filter((one) => kept.has(one.key)),
    series: alone.map((one) => ({ ...one, values: one.values.filter((_, at) => kept.has(xs[at].key)) })),
    cut: cut || (isWhole ? '' : 'groups'),
  }
}

async function readBars(ask, tile, fields, { domain }) {
  const x = dimensionFrom(tile.part ? `${tile.by}:${tile.part}` : tile.by, fields)
  if (!x) {
    throw new Error(t('Could not be read.'))
  }
  const by = (tile.drawn !== 'pie' && tile.then_by && dimensionFrom(tile.then_by, fields)) || null
  const chart = { kind: tile.drawn || 'bar', measure: measureOf(tile, fields), x, by, stacked: isAddedUp(tile), order: tile.order || '' }
  const askGroups = (body) => ask('read_group', body)
  if (isAddedUp(tile)) {
    return { ...(await readChart(askGroups, domain, chart)), chart }
  }
  const told = new Set()
  const dimensions = by ? [x, by] : [x]
  const read = await readChart(askingFor(tile, dimensions, askGroups, told), domain, chart)
  return { ...withoutRest(withGaps(read, dimensions, told), chart.kind === 'pie'), chart }
}

async function readRecords(ask, tile, fields, { domain }) {
  const columns = tile.fields.map((name) => fields[name]).filter(Boolean)
  const order = tile.sort ? `${tile.sort}${tile.down ? ' desc' : ''}` : ''
  const { records } = await ask('search', { domain, fields: columns.map((field) => field.name), limit: tile.most || LISTED, ...(order ? { order } : {}) })
  return { records, columns }
}

const READERS = { number: readNumber, chart: readBars, records: readRecords }
// `ask(action, body)`: a question about the tile's model; `picked`: what a reader chose of what it follows.
export const readTile = (ask, tile, fields, today, picked) => READERS[tile.type](ask, tile, fields, questionOf(tile, fields, today, picked), today)

// What makes a tile ask again when it changes: all but how it looks and where it stands, and what it follows, which counts once something
// is picked (askedFor in chosen.js).
const ONLY_LOOKS = ['id', 'col', 'span', 'row', 'rows', 'title', 'tone', 'roles', 'goal', 'less', 'follows']
export const askedBy = (tile) => JSON.stringify(Object.entries(tile).filter(([key]) => !ONLY_LOOKS.includes(key)))

// Why a tile is empty for whoever edits the dashboard. It is found out with their own rights, so it says nothing about others.
export const WHY_LOST = t('Its app may not be installed, or you may not see what it is about. Those who may see it still do.')

// The address of the records behind a tile, or of one of them, in the first entry of the menu that lists such records; empty where
// the person has none.
export function addressOf(menus, tile, domain, words, record = '') {
  const found = firstMenuOf(menus, tile.model)
  return found ? hashOf(routeOf({ action: found.action, record, links: [], from: null }, { m: found.root, ...(domain.length ? { d: JSON.stringify(domain), dn: words } : {}) })) : ''
}
