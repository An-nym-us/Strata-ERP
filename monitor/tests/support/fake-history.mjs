// A small history database in memory that answers the hub's roll-up statements over raw samples and rolled-up ones.
import { SQL_DELETE_ROLLUPS_AHEAD, SQL_DELETE_SAMPLES_AHEAD, SQL_FORGET_SEEN_AHEAD, SQL_LIST_LATEST_ROLLUPS, SQL_LIST_RAW_SAMPLES_BETWEEN, SQL_LIST_ROLLUP_SAMPLES_BETWEEN, SQL_UPSERT_ROLLUP } from '../../src/sql.mjs'

// The rows of one source within a time, the oldest first, at most `limit`.
function rowsBetween(rows, [source, kind, from, until, limit]) {
  return rows
    .filter((row) => row.source === source && row.kind === kind && row.taken_at >= from && row.taken_at < until)
    .sort((left, right) => left.taken_at - right.taken_at)
    .slice(0, limit)
}

// Every source among the samples, with the start of its last rolled-up sample of one step before a time.
function latestRollups(raw, rollups, [stepSeconds, until]) {
  const sources = new Map([...raw, ...rollups].map((row) => [`${row.source} ${row.kind}`, { source: row.source, kind: row.kind, latest: null }]))
  for (const row of rollups.filter((one) => one.step_seconds === stepSeconds && one.taken_at < until)) {
    const seen = sources.get(`${row.source} ${row.kind}`)
    seen.latest = seen.latest === null || row.taken_at > seen.latest ? row.taken_at : seen.latest
  }
  return [...sources.values()].sort((left, right) => left.source.localeCompare(right.source))
}

// Takes the rows from one time to another out of a list, of one step where that is given.
function removeBetween(rows, [from, until, stepSeconds]) {
  const isKept = (row) => row.taken_at < from || row.taken_at >= until || row.step_seconds !== stepSeconds
  rows.splice(0, rows.length, ...rows.filter(isKept))
  return { rowCount: 0 }
}

// `raw` and `rollups` are the caller's own lists; `written` holds every rollup in the order it was written, `read` how many
// samples each question gave.
export function createFakeHistory(raw, rollups = []) {
  const written = []
  const read = []
  const readRows = (rows) => {
    read.push(rows.length)
    return { rows }
  }
  return {
    written,
    read,
    async query(statement, parameters) {
      if (statement === SQL_DELETE_SAMPLES_AHEAD || statement === SQL_DELETE_ROLLUPS_AHEAD) {
        return removeBetween(statement === SQL_DELETE_SAMPLES_AHEAD ? raw : rollups, parameters)
      }
      if (statement === SQL_FORGET_SEEN_AHEAD) {
        return { rowCount: 0 } // no sources of their own here
      }
      if (statement === SQL_LIST_LATEST_ROLLUPS) {
        return { rows: latestRollups(raw, rollups, parameters) }
      }
      if (statement === SQL_LIST_RAW_SAMPLES_BETWEEN) {
        return readRows(rowsBetween(raw, parameters))
      }
      if (statement === SQL_LIST_ROLLUP_SAMPLES_BETWEEN) {
        return readRows(rowsBetween(rollups.filter((row) => row.step_seconds === parameters[5]), parameters))
      }
      if (statement === SQL_UPSERT_ROLLUP) {
        const [source, kind, stepSeconds, takenAt, text] = parameters
        const row = { source, kind, step_seconds: stepSeconds, taken_at: takenAt, data: JSON.parse(text) }
        const existing = rollups.findIndex((one) => one.source === source && one.kind === kind && one.step_seconds === stepSeconds && one.taken_at.getTime() === takenAt.getTime())
        rollups.splice(existing < 0 ? rollups.length : existing, existing < 0 ? 0 : 1, row)
        written.push(row)
        return { rowCount: 1 }
      }
      throw new Error(`unexpected statement: ${statement.slice(0, 60)}`)
    },
  }
}
