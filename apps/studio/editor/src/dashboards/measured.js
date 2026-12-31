// What a number, a chart and each value of a table add up, and how it is written. Asked of the tile, or of { measure, how } alone.
import { COUNT, digitsOfMeasure, showMeasure } from '@client/charts/measures.js'
import { formatNumber } from '@client/server/moments.js'
import { t } from '@client/shared/texts.js'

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
export const isAddedUp = (tile) => !tile.measure || !tile.how || tile.how === 'sum'
export const totalOf = (tile) => (tile.measure ? `${tile.measure}:${tile.how || 'sum'}` : COUNT)

// How such a number is written: { digits, show(value) }. An average of whole numbers is seldom one.
export function waysToShow({ how }, measure) {
  const isBetween = how === 'avg' && measure.field?.type === 'integer'
  return { digits: isBetween ? 1 : digitsOfMeasure(measure), show: (value) => (isBetween ? formatNumber(value, 1) : showMeasure(measure, value)) }
}
