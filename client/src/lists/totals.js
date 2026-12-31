// The total under a column: which one its view asks for, what the server is asked for it, how it reads, and the total of lines that
// are on the screen and not saved yet, added up digit by digit and not as doubles, which would make 0.1 and 0.2 more than 0.3.
import { digitsOf, formatValue, hoursText, isNumber } from '../shared/format.js'

// How a column is totalled: 'sum' (sum="Total"), 'avg' (avg="On average"), or '' where the view asks for nothing.
export const totalledBy = ({ sum, avg, field }) => (isNumber(field) && ((sum && 'sum') || (avg && 'avg'))) || ''
// What the view calls it.
export const wordsOfTotal = ({ sum, avg }) => sum || avg
export const askedTotal = (column) => `${column.name}:${totalledBy(column)}`

// The field a total reads as: whole numbers have an average that is none.
const readAs = (column) => (totalledBy(column) === 'avg' && column.field.type === 'integer' ? { ...column.field, type: 'float' } : column.field)
// A column of hours reads 1:35, and so does its total: a minute is less than two decimals tell.
const isHours = (column) => column.widget === 'float_time'
export const digitsOfTotal = (column, currency) => (isHours(column) ? 6 : digitsOf(readAs(column), currency))
const numberText = (value, column, currency) => (isHours(column) ? hoursText(value) : formatValue(value, readAs(column), 'second', currency))
// `currency`: the one all that was added up is in (currencyOf, store.js), or null for a bare number.
export const totalText = (value, column, currency) => (typeof value === 'number' ? numberText(value, column, currency) : '')

// ---- lines on the screen --------------------------------------------------------------------------

// A number as a whole one and how many of its last digits are decimals: 12.5 is 125 and 1. By the shortest text that is it, which
// is what was typed or sent.
function wholeAndDecimals(number) {
  const [, sign, whole, part = '', power = '0'] = /^(-?)(\d+)(?:\.(\d+))?(?:e([+-]\d+))?$/u.exec(String(number))
  const decimals = part.length - Number(power)
  const digits = BigInt(`${sign}${whole}${part}`)
  return decimals < 0 ? { digits: digits * (10n ** BigInt(-decimals)), decimals: 0 } : { digits, decimals }
}

// One whole number by another above nothing, to the nearest whole one, and away from zero where two are as near.
function dividedBy(number, by) {
  const size = number < 0n ? -number : number
  const nearest = ((2n * size) + by) / (2n * by)
  return number < 0n ? -nearest : nearest
}

// The total of `values`, those of one column in every line, to as many decimals as it is shown with; null where none says a number.
export function totalOfLines(column, values, currency) {
  const numbers = values.filter((value) => Number.isFinite(value)).map(wholeAndDecimals)
  if (!numbers.length) {
    return null
  }
  const most = Math.max(...numbers.map((one) => one.decimals))
  const sum = numbers.reduce((so, one) => so + (one.digits * (10n ** BigInt(most - one.decimals))), 0n)
  const count = totalledBy(column) === 'avg' ? BigInt(numbers.length) : 1n
  const shown = digitsOfTotal(column, currency)
  return Number(`${dividedBy(sum * (10n ** BigInt(shown)), count * (10n ** BigInt(most)))}e-${shown}`)
}
