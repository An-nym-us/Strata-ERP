// The monitor's own PostgreSQL history store: schema creation, source state, raw samples, hub-written rollups,
// series input at the resolution a range needs, and batched tier pruning.
import { again } from './again.mjs'
import {
  ONE_MINUTE_STEP_SECONDS,
  TEN_SECOND_STEP_SECONDS,
  aggregateSamples,
  bucketStartMilliseconds,
  groupSamplesByBucket,
} from './rollup.mjs'
import { SERIES_POINT_LIMIT, SERIES_ROUTE_LIMIT, resolutionForMinutes } from './series.mjs'
import { DEFAULT_SILENT_AFTER_SECONDS, summarizeSources } from './sources.mjs'
import {
  SCHEMA_STATEMENTS,
  SQL_BEGIN,
  SQL_COMMIT,
  SQL_DELETE_OLD_ROLLUPS,
  SQL_DELETE_OLD_SAMPLES,
  SQL_DELETE_ROLLUPS_AHEAD,
  SQL_DELETE_ROLLUPS_BEYOND_SIZE,
  SQL_DELETE_SAMPLES_AHEAD,
  SQL_DELETE_SOURCE,
  SQL_FORGET_SEEN_AHEAD,
  SQL_INSERT_SAMPLE,
  SQL_LIST_LATEST_ROLLUPS,
  SQL_LIST_RAW_SAMPLES_BETWEEN,
  SQL_LIST_ROLLUP_SAMPLES_BETWEEN,
  SQL_LIST_SERIES,
  SQL_LIST_SOURCES,
  SQL_REGISTER_SOURCE,
  SQL_ROLLBACK,
  SQL_TOUCH_SOURCE,
  SQL_UPSERT_ROLLUP,
} from './sql.mjs'

export const RETENTION_BATCH_SIZE = 10000
export const RETENTION_INTERVAL_MS = 60 * 60 * 1000
export const SAMPLE_RETENTION_MS = 60 * 60 * 1000
export const TEN_SECOND_RETENTION_MS = 2 * 24 * 60 * 60 * 1000
export const DEFAULT_KEEP_DAYS = 90
export const ROLLUP_INTERVAL_MS = 2000
// Megabytes of one-minute rollups kept for one source: 90 days of a busy server have about half of it.
export const DEFAULT_KEEP_MEGABYTES = 300
// How long after its end a bucket is rolled up: longer than a report may take to be stored (database.mjs), so that each
// bucket is read once, whole.
export const ROLLUP_DELAY_MS = 5000
// How far ahead of now rows are removed that a clock once ahead left behind. No further: where the clock is behind instead,
// as after a flat battery, these rows are the history, and only so much of it is lost.
export const AHEAD_REMOVED_MS = 10 * 60 * 1000
// Samples and sources this little ahead stay: a clock set right by a moment made them.
export const AHEAD_KEPT_MS = 60 * 1000
// Samples read at once: more than any one bucket has, few enough that nobody else waits for them.
export const ROLLUP_READ_ROWS = 240

// Raised when a report tries to use a name already watched as a PostgreSQL source, or the other way around.
export class SourceKindConflictError extends Error {
  constructor(name) {
    super(`source "${name}" is already registered with another kind`)
    this.name = 'SourceKindConflictError'
  }
}

// Creates any missing monitor tables and the lookup index on the hub's own database.
export async function initializeStorage(pool) {
  await Array.fromAsync(SCHEMA_STATEMENTS, (statement) => pool.query(statement)) // one after the other: each needs those before it
}

// Runs one unit of work on a checked-out connection and rolls back on every thrown error.
async function withTransaction(pool, work) {
  const client = await pool.connect()
  let isBroken = false
  try {
    await client.query(SQL_BEGIN)
    const result = await work(client)
    await client.query(SQL_COMMIT)
    return result
  } catch (error) {
    try {
      await client.query(SQL_ROLLBACK)
    } catch {
      isBroken = true // the original failure is the one worth reporting; this connection is not used again
    }
    throw error
  } finally {
    client.release(isBroken)
  }
}

// Registers a watched PostgreSQL without pretending it has answered yet; an existing heard time is preserved.
export async function registerWatchSource(pool, name, now) {
  const result = await pool.query(SQL_REGISTER_SOURCE, [name, 'postgres', now])
  if (result.rowCount !== 1) {
    throw new SourceKindConflictError(name)
  }
}

// Stores one sample and advances the source's last-heard time in the same transaction.
export async function recordSample(pool, source, kind, data, now) {
  await withTransaction(pool, async (client) => {
    const touched = await client.query(SQL_TOUCH_SOURCE, [source, kind, now])
    if (touched.rowCount !== 1) {
      throw new SourceKindConflictError(source)
    }
    await client.query(SQL_INSERT_SAMPLE, [source, kind, now, JSON.stringify(data)])
  })
}

// Removes a source and, through the foreign key cascade, all of its samples.
export async function deleteSource(pool, name) {
  const result = await pool.query(SQL_DELETE_SOURCE, [name])
  return result.rowCount > 0
}

// Returns every source with its liveness state and latest sample data.
export async function listOverview(pool, now, silentAfterSeconds = DEFAULT_SILENT_AFTER_SECONDS) {
  const result = await pool.query(SQL_LIST_SOURCES, [new Date(now)])
  return summarizeSources(result.rows, now, silentAfterSeconds)
}

// Returns at most SERIES_POINT_LIMIT ordered samples from the window at the resolution that covers its range.
export async function listSeries(pool, { source, kind, minutes, now }) {
  const until = new Date(now)
  const cutoff = new Date(until.getTime() - (minutes * 60 * 1000))
  const bucketWidthMs = (minutes * 60 * 1000) / SERIES_POINT_LIMIT
  const stepSeconds = resolutionForMinutes(minutes)
  const result = await pool.query(SQL_LIST_SERIES, [source, kind, cutoff, bucketWidthMs, SERIES_POINT_LIMIT, until, stepSeconds, SERIES_ROUTE_LIMIT])
  return result.rows.map((row) => ({
    taken_at: new Date(row.taken_at).toISOString(),
    data: row.data,
  }))
}

// Deletes one tier's expired rows in statements of at most `parameters[1]` rows until its backlog is gone.
async function deleteExpiredBatches(pool, statement, parameters) {
  let removed = 0
  for await (const { rowCount } of again(() => pool.query(statement, parameters))) {
    removed += rowCount
    if (rowCount < parameters[1]) {
      break
    }
  }
  return removed
}

// Holds the sources to their size, one after the other, each once a day in an hour of its own, since all rows of one are
// looked at.
async function pruneLargeSources(pool, nowMs, keepMegabytes) {
  const hour = Math.floor(nowMs / RETENTION_INTERVAL_MS) % 24
  const { rows } = await pool.query(SQL_LIST_LATEST_ROLLUPS, [ONE_MINUTE_STEP_SECONDS, new Date(nowMs)])
  const results = await Array.fromAsync(rows.filter((_, position) => position % 24 === hour), ({ source, kind }) =>
    pool.query(SQL_DELETE_ROLLUPS_BEYOND_SIZE, [source, kind, ONE_MINUTE_STEP_SECONDS, keepMegabytes * 1000 * 1000]))
  return results.reduce((removed, { rowCount }) => removed + rowCount, 0)
}

// Deletes expired rows per tier in batches: raw samples after one hour, 10-second rollups after two days and
// one-minute rollups after `keepDays` days, or earlier where a source has more than `keepMegabytes` of them.
export async function pruneOldSamples(pool, now, keepDays = DEFAULT_KEEP_DAYS, keepMegabytes = DEFAULT_KEEP_MEGABYTES) {
  const nowMs = new Date(now).getTime()
  let removed = 0
  removed += await deleteExpiredBatches(pool, SQL_DELETE_OLD_SAMPLES, [new Date(nowMs - SAMPLE_RETENTION_MS), RETENTION_BATCH_SIZE])
  removed += await deleteExpiredBatches(pool, SQL_DELETE_OLD_ROLLUPS, [
    new Date(nowMs - TEN_SECOND_RETENTION_MS),
    RETENTION_BATCH_SIZE,
    TEN_SECOND_STEP_SECONDS,
  ])
  removed += await deleteExpiredBatches(pool, SQL_DELETE_OLD_ROLLUPS, [
    new Date(nowMs - (keepDays * 24 * 60 * 60 * 1000)),
    RETENTION_BATCH_SIZE,
    ONE_MINUTE_STEP_SECONDS,
  ])
  return removed + await pruneLargeSources(pool, nowMs, keepMegabytes)
}

// Aggregates one bucket's samples and upserts its rollup row.
async function writeRollupBucket(pool, stepSeconds, group) {
  const data = aggregateSamples(group.kind, group.samples)
  await pool.query(SQL_UPSERT_ROLLUP, [group.source, group.kind, stepSeconds, new Date(group.bucketStart), JSON.stringify(data)])
}

// How each step is made: from which samples, and how far back these go.
const ROLLUP_STEPS = [
  { stepSeconds: TEN_SECOND_STEP_SECONDS, statement: SQL_LIST_RAW_SAMPLES_BETWEEN, more: [], reachMs: SAMPLE_RETENTION_MS },
  { stepSeconds: ONE_MINUTE_STEP_SECONDS, statement: SQL_LIST_ROLLUP_SAMPLES_BETWEEN, more: [TEN_SECOND_STEP_SECONDS], reachMs: TEN_SECOND_RETENTION_MS },
]

// Rolls up one source's samples from `start` to `cutoff`, some hundred at a time.
async function rollUpSource(pool, { stepSeconds, statement, more }, { source, kind }, start, cutoff) {
  let written = 0
  let from = start
  if (from >= cutoff) {
    return written
  }
  const readNext = () => pool.query(statement, [source, kind, new Date(from), new Date(cutoff), ROLLUP_READ_ROWS, ...more])
  for await (const { rows } of again(readNext)) {
    const groups = groupSamplesByBucket(rows, stepSeconds)
    const isWhole = rows.length < ROLLUP_READ_ROWS
    if (!isWhole && groups.length > 1) {
      groups.pop() // its rest was not read: the next round begins with it
    }
    await Array.fromAsync(groups, (group) => writeRollupBucket(pool, stepSeconds, group))
    written += groups.length
    from = isWhole ? cutoff : groups.at(-1).bucketStart + (stepSeconds * 1000)
    if (from >= cutoff) {
      break
    }
  }
  return written
}

// Removes the samples a clock once ahead left behind before their time comes, and with them that a source was heard then,
// or a server that is gone would show as live at that moment. The rollups' own part is in rollUpStep.
async function removeWhatIsAhead(pool, nowMs) {
  const window = [new Date(nowMs + AHEAD_KEPT_MS), new Date(nowMs + AHEAD_REMOVED_MS)]
  await pool.query(SQL_DELETE_SAMPLES_AHEAD, window)
  await pool.query(SQL_FORGET_SEEN_AHEAD, window)
}

// Rolls up the completed buckets of one step that are not written yet, source by source. One that is written although it is
// not over is of a clock once ahead, and would stand for the real one.
async function rollUpStep(pool, step, nowMs) {
  const cutoff = bucketStartMilliseconds(nowMs - ROLLUP_DELAY_MS, step.stepSeconds)
  const oldest = bucketStartMilliseconds(nowMs - step.reachMs, step.stepSeconds)
  // review: the hub's own clock decides: one that jumps, or two hubs on one database, may delete only what can be made again
  await pool.query(SQL_DELETE_ROLLUPS_AHEAD, [new Date(cutoff), new Date(nowMs + AHEAD_REMOVED_MS), step.stepSeconds])
  const { rows } = await pool.query(SQL_LIST_LATEST_ROLLUPS, [step.stepSeconds, new Date(cutoff)])
  const written = await Array.fromAsync(rows, (row) => {
    const next = row.latest === null ? oldest : Math.max(oldest, new Date(row.latest).getTime() + (step.stepSeconds * 1000))
    return rollUpSource(pool, step, row, next, cutoff)
  })
  return written.reduce((sum, buckets) => sum + buckets, 0)
}

// Writes the hub's completed 10-second and one-minute rollups; safe to call again for the same time.
export async function rollUpSamples(pool, now) {
  const nowMs = new Date(now).getTime()
  if (!Number.isFinite(nowMs)) {
    throw new Error('rollup time must be valid')
  }
  await removeWhatIsAhead(pool, nowMs)
  const [tenSeconds, oneMinute] = ROLLUP_STEPS
  const tenSecondBuckets = await rollUpStep(pool, tenSeconds, nowMs)
  const minuteBuckets = await rollUpStep(pool, oneMinute, nowMs)
  return { tenSecondBuckets, minuteBuckets }
}

// Packages the storage operations behind the small interface the HTTP server and schedulers use. Each use has a pool of its
// own (database.mjs), so that neither the page nor the upkeep takes the connections that reports need.
export function createMonitorStore({ reports, reading, upkeep }) {
  return {
    initialize: () => initializeStorage(upkeep),
    registerWatch: (name, now) => registerWatchSource(upkeep, name, now),
    recordReport: (name, data, now) => recordSample(reports, name, 'strata', data, now),
    recordWatchSample: (name, data, now) => recordSample(reports, name, 'postgres', data, now),
    deleteSource: (name) => deleteSource(upkeep, name),
    listOverview: (now, silentAfterSeconds) => listOverview(reading, now, silentAfterSeconds),
    listSeries: (request) => listSeries(reading, request),
    prune: (now, keepDays, keepMegabytes) => pruneOldSamples(upkeep, now, keepDays, keepMegabytes),
    rollUp: (now) => rollUpSamples(upkeep, now),
  }
}
