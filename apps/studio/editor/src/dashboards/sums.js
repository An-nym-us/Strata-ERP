// Numbers that are worked out of others on the same dashboard: which tiles one is made of, what it comes to, and how that is written. The
// ways are a closed list; nothing a person typed is ever run, and the server is asked nothing.
import { formatNumber } from '@client/server/moments.js'
import { t } from '@client/shared/texts.js'
import { partFor } from './chosen.js'
import { waysToShow } from './measured.js'

export const WAYS = [['plus', t('add')], ['minus', t('take away')], ['times', t('times')], ['divided', t('divide by')], ['percent', t('say it as percent of')]]
const SIGNS = { plus: '+', minus: '−', times: '×', divided: '÷' }
const COMES_TO = {
  plus: (one, other) => one + other,
  minus: (one, other) => one - other,
  times: (one, other) => one * other,
  divided: (one, other) => one / other,
  percent: (one, other) => (100 * one) / other,
}
const DIGITS = 15 // of a number written with tens that a computer keeps
// Without what counting in halves leaves behind the last of these digits: 0.3 - 0.1 - 0.2 is a little less than 0 for a computer, and
// what is divided by it would be a number.
function withoutRest(result, ...from) {
  const before = Math.ceil(Math.log10(Math.max(...from.map(Math.abs)) || 1))
  return Number(result.toFixed(Math.min(Math.max(DIGITS - before, 0), 100)))
}
// What two numbers come to; null where one of them is none, or where it is no number, as something divided by 0.
export function workedOut(how, one, other) {
  if (one === null || other === null) {
    return null
  }
  const exactly = COMES_TO[how](one, other)
  const result = how === 'plus' || how === 'minus' ? withoutRest(exactly, one, other) : exactly
  return Number.isFinite(result) ? result || 0 : null // no minus before a 0
}

// How a number is written: { kind: 'money', 'whole' or '', digits, show(value) }; and one that was typed.
const MOST_DECIMALS = 2
const withDigits = (digits, kind = '') => ({ kind, digits, show: (value) => formatNumber(value, digits) })
const numberTyped = (text) => withDigits((text.split('.')[1] || '').length, text.includes('.') ? '' : 'whole')

// ---- which tiles ----

export const isNumber = (tile) => tile.type === 'number' || tile.type === 'sum'
const partsOf = (tile) => (tile?.type === 'sum' ? [tile.first, tile.second].filter(Boolean) : [])
// The ids of all a tile is made of, however far away; each is gone to once.
export function madeOf(items, id) {
  const met = new Set()
  const waiting = [id]
  while (waiting.length) {
    const next = waiting.pop()
    const tile = items.find((one) => one.id === next)
    const further = partsOf(tile).filter((part) => !met.has(part))
    further.forEach((part) => met.add(part))
    waiting.push(...further)
  }
  return met
}
// The sums that cannot be there without a tile.
export const restingOn = (items, id) => items.filter((tile) => tile.type === 'sum' && madeOf(items, tile.id).has(id))
// The tiles a sum can be made of: the numbers that are not made of it themselves.
export const partsFor = (items, sum) => items.filter((tile) => isNumber(tile) && tile.id !== sum.id && !madeOf(items, tile.id).has(sum.id))

// The sum a new tile begins as: of the first two numbers there are, in the order they are read in.
export function firstSum(items) {
  const [first, second] = items.filter(isNumber).sort((one, other) => one.row - other.row || one.col - other.col)
  return { first: first.id, how: 'plus', ...(second ? { second: second.id } : { number: '0' }) }
}

// What a sum says of itself: "Sold ÷ Orders".
export function wordsOfSum(tile, items) {
  const nameOf = (id) => {
    const { type, title = '' } = items.find((one) => one.id === id) || {}
    return title.trim() || (type === 'sum' ? t('Worked out') : t('A number'))
  }
  const [one, other] = [nameOf(tile.first), tile.second ? nameOf(tile.second) : numberTyped(tile.number).show(Number(tile.number))]
  return tile.how === 'percent' ? t('{0} as percent of {1}', one, other) : `${one} ${SIGNS[tile.how]} ${other}`
}

// The names of what a reader chose and a sum does not follow: `aside` nothing it is made of does, `partly` some of it does.
export function partOfSum(tile, items, filters, chosen) {
  const made = madeOf(items, tile.id)
  const parts = items.filter((one) => made.has(one.id) && one.type === 'number').map((one) => partFor(one, filters, chosen))
  const namesIn = (holds) => [...new Set(parts.flatMap((part) => part.aside))].filter(holds)
  const isAll = (name) => parts.every((part) => part.aside.includes(name))
  return { aside: namesIn(isAll), partly: namesIn((name) => !isAll(name)) }
}

// ---- how it is written ----

const neededDigits = (value) => [0, 1].find((digits) => Number(value.toFixed(digits)) === Number(value.toFixed(MOST_DECIMALS))) ?? MOST_DECIMALS
// How a number is written that a tile read.
export function numberRead(tile, measure) {
  const ways = waysToShow(tile, measure)
  return { ...ways, kind: measure.field?.type === 'monetary' ? 'money' : ways.digits ? '' : 'whole' }
}

// The same for what two of these come to.
function writtenAs(how, one, other, value) {
  if (how === 'percent') {
    return { kind: '', digits: 1, show: (percent) => `${formatNumber(percent, 1)}%` }
  }
  const [money, more] = [one, other].filter((part) => part.kind === 'money')
  if (how === 'plus' || how === 'minus') {
    return one.kind && one.kind === other.kind ? one : withDigits(MOST_DECIMALS)
  }
  return money && !more ? money : withDigits(neededDigits(value ?? 0), how === 'times' && one.kind === 'whole' && other.kind === 'whole' ? 'whole' : '')
}

// ---- what it comes to ----

// What a part has to say: { state: 'asked' while it is on its way, 'failed' or 'read'; asks: what to call to ask once more; asOf, and
// readAt, that moment in milliseconds, of one that is not followed; narrowed, value, ways }.
const TYPED = { state: 'read', asks: [], asOf: '', narrowed: false }
// The same for a sum, of what its parts say; `get(id)` gives that, null for a tile that is not there. Nothing is worked out of an old
// number and a new one: as long as one is on its way the sum is as well.
export function summed(tile, get) {
  const typed = tile.second ? null : { ...TYPED, value: Number(tile.number), ways: numberTyped(tile.number || '0') }
  const parts = [get(tile.first), typed || get(tile.second)]
  const stateIs = (state) => parts.some((part) => part?.state === state)
  // Each once, by however many ways it is come to: of twenty sums that are twice each other there are half a million.
  const asksOf = (holds) => [...new Set(parts.filter((part) => part && holds(part)).flatMap((part) => part.asks))]
  if (stateIs('failed') || parts.includes(null)) {
    return { state: 'failed', asks: asksOf((part) => part.state === 'failed') }
  }
  if (stateIs('asked')) {
    return { state: 'asked', asks: [] }
  }
  const [one, other] = parts
  const value = workedOut(tile.how, one.value, other.value)
  const [oldest = TYPED] = parts.filter((part) => part.asOf).sort((first, second) => first.readAt - second.readAt) // the sum is no newer
  return {
    state: 'read',
    value,
    ways: writtenAs(tile.how, one.ways, other.ways, value),
    asOf: oldest.asOf,
    readAt: oldest.readAt,
    narrowed: one.narrowed || other.narrowed,
    asks: asksOf((part) => part.asOf),
  }
}
