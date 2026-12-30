// Validates /api/series parameters, picks the stored resolution for the range and keeps at most 2,000 points.
import { isValidSourceName } from './names.mjs'

export const SERIES_POINT_LIMIT = 2000
// Routes given for one series, the busiest: as many as the page draws (MAX_ROUTE_SERIES, page.js).
export const SERIES_ROUTE_LIMIT = 8
export const SERIES_KINDS = new Set(['strata', 'postgres'])
export const RAW_SERIES_MAX_MINUTES = 60
export const TEN_SECOND_SERIES_MAX_MINUTES = 2 * 24 * 60
export const MAX_SERIES_MINUTES = 90 * 24 * 60

// The stored resolution a range is read from: one-second raw samples up to an hour, ten-second rollups up to two
// days and one-minute rollups up to ninety days.
export function resolutionForMinutes(minutes) {
  if (minutes <= RAW_SERIES_MAX_MINUTES) {
    return 1
  }
  if (minutes <= TEN_SECOND_SERIES_MAX_MINUTES) {
    return 10
  }
  return 60
}

// Reads source, kind and minutes, accepting only an integer from 1 through 129,600 (90 days).
export function readSeriesParameters(searchParameters) {
  const source = searchParameters.get('source')
  if (!isValidSourceName(source)) {
    throw new Error('source must be 1 to 64 letters, digits, dots, underscores or hyphens, and not . or ..')
  }
  const kind = searchParameters.get('kind')
  if (!SERIES_KINDS.has(kind)) {
    throw new Error('kind must be strata or postgres')
  }
  const minutesText = searchParameters.get('minutes')
  if (minutesText === null || !/^\d+$/u.test(minutesText)) {
    throw new Error(`minutes must be a whole number from 1 to ${MAX_SERIES_MINUTES}`)
  }
  const minutes = Number(minutesText)
  if (!Number.isSafeInteger(minutes) || minutes < 1 || minutes > MAX_SERIES_MINUTES) {
    throw new Error(`minutes must be a whole number from 1 to ${MAX_SERIES_MINUTES}`)
  }
  return { source, kind, minutes }
}

// Selects at most limit points, including the first and last, spread evenly across the ordered input.
export function thinEvenly(points, limit = SERIES_POINT_LIMIT) {
  if (!Number.isSafeInteger(limit) || limit < 1) {
    throw new Error('limit must be a positive whole number')
  }
  if (points.length <= limit) {
    return points.slice()
  }
  if (limit === 1) {
    return [points[0]]
  }
  const thinned = []
  for (let position = 0; position < limit; position += 1) {
    const index = Math.floor((position * (points.length - 1)) / (limit - 1))
    thinned.push(points[index])
  }
  return thinned
}
