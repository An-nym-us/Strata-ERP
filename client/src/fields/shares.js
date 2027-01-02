// Shares and how far something is, as they read and as they are typed: 0.125 is "12.5 %" (the widget "percentage"), 40 of
// 200 is "40 / 200" (the widget "progressbar").
import { formatNumber, usualWays } from '../server/moments.js'
import { readNumber } from '../search/offers.js'

const MOST_DECIMALS = 4 // shown where nothing says how many are kept
const EXACT = 15 // digits a number holds for certain: rounded to them, 0.07 * 100 is 7 and not 7.000000000000001
const PERCENT = '\u00a0%' // the space keeps the mark on the line of its number
const WHOLE = 100 // what a bar is full at, unless its view says another number

const exactly = (number) => Number(number.toPrecision(EXACT))

// A number with those of its decimals that say something, and at most `most` of them: 12.50 reads 12.5. '' for what is no number.
export function shortNumber(value, most = MOST_DECIMALS) {
  if (!Number.isFinite(value)) {
    return ''
  }
  const number = exactly(value)
  const certain = Math.max(EXACT - String(Math.trunc(Math.abs(number))).length, 0) // decimals: what comes after them is dust
  const [, decimals = ''] = number.toFixed(Math.min(most, certain)).split('.')
  return formatNumber(number, decimals.replace(/0+$/u, '').length)
}

// How a share reads: 0.5 is "50 %". `digits` is how many decimals the share itself is kept with, two more than its percentage has.
export function percentText(value, digits) {
  const text = Number.isFinite(value) ? shortNumber(value * WHOLE, Number.isInteger(digits) ? Math.max(digits - 2, 0) : MOST_DECIMALS) : ''
  return text && text + PERCENT
}

// The number a person typed, or null. Their own decimal sign counts; the other one does too where it cannot be
// the mark between thousands: "12,5" and "0,125" are read by everyone, "1,234" is a thousand to who writes "1,234.5".
export function typedNumber(text) {
  const { decimal } = usualWays()
  const plain = text.replace(/\s/gu, '')
  const thousands = decimal === ',' ? /^-?[1-9]\d{0,2}(?:\.\d{3})+(?:,\d*)?$/u : /^-?[1-9]\d{0,2}(?:,\d{3})+(?:\.\d*)?$/u
  return readNumber(thousands.test(plain) ? plain : plain.replace(/[.,]/gu, decimal))
}

// The share a person typed as a percentage, with the mark or without: "50 %" is 0.5. Null for an empty text, undefined for what
// is no number.
export function percentFrom(text) {
  if (!text.trim()) {
    return null
  }
  const number = typedNumber(text.replace(/%\s*$/u, ''))
  return number === null ? undefined : exactly(number / WHOLE)
}

// The number at which a bar is full: what its view says, or 100 where that is no number above zero.
export const fullAt = (most) => (Number.isFinite(most) && most > 0 ? most : WHOLE)

// How far `value` is on the way to `most`: the share of the bar that is filled, 0 to 1, and the words beside it, which say the
// real number also where the bar is full.
export function progressOf(value, most) {
  const text = shortNumber(value)
  if (!text) {
    return { share: 0, text }
  }
  const full = fullAt(most)
  return { share: Math.min(Math.max(value / full, 0), 1), text: full === WHOLE ? text + PERCENT : `${text} / ${shortNumber(full)}` }
}
