// Runs one fixed-query PostgreSQL collector round and shapes its numbers for storage and charts.
import {
  STATEMENT_ROW_LIMIT,
  STATEMENT_START_PATTERN,
  STATEMENT_TEXT_LIMIT,
  keepStatementText,
} from './pg-statements.mjs'
import {
  SQL_PG_STAT_STATEMENTS_AVAILABLE,
  SQL_POSTGRES_ACTIVITY,
  SQL_POSTGRES_CHECKPOINTS_NEW,
  SQL_POSTGRES_CHECKPOINTS_OLD,
  SQL_POSTGRES_DATABASE_SIZE,
  SQL_POSTGRES_DATABASE_STATS,
  SQL_POSTGRES_FROZEN_XID_AGE,
  SQL_POSTGRES_RECOVERY,
  SQL_POSTGRES_REPLICATION,
  SQL_POSTGRES_SERVER,
  SQL_POSTGRES_WAITING_LOCKS,
  SQL_TOP_STATEMENTS,
} from './sql.mjs'

export const DEFAULT_DATABASE_SIZE_INTERVAL_MS = 60 * 1000

// Converts PostgreSQL bigint/numeric text or a number into a finite JavaScript number.
function numberOf(value) {
  const number = Number(value ?? 0)
  return Number.isFinite(number) ? number : 0
}

// Converts a PostgreSQL timestamptz value into an ISO string.
function isoTime(value) {
  if (value instanceof Date) {
    return value.toISOString()
  }
  return value === null || value === undefined ? null : new Date(value).toISOString()
}

// Sums grouped activity rows into state/wait counts and the three age figures the charts use.
function summarizeActivity(rows) {
  const byState = {}
  const byWaitEventType = {}
  let idleInTransaction = 0
  let oldestTransaction = 0
  let longestStatement = 0
  for (const row of rows) {
    const connections = numberOf(row.connections)
    byState[row.state] = (byState[row.state] ?? 0) + connections
    byWaitEventType[row.wait_event_type] = (byWaitEventType[row.wait_event_type] ?? 0) + connections
    idleInTransaction += numberOf(row.idle_in_transaction)
    oldestTransaction = Math.max(oldestTransaction, numberOf(row.oldest_transaction_seconds))
    longestStatement = Math.max(longestStatement, numberOf(row.longest_statement_seconds))
  }
  return {
    connections: { by_state: byState, by_wait_event_type: byWaitEventType, idle_in_transaction: idleInTransaction },
    oldest_transaction_seconds: oldestTransaction,
    longest_statement_seconds: longestStatement,
  }
}

// Reads checkpoints from the view provided by the server's major version.
async function readCheckpoints(queryable, versionNumber) {
  const statement = versionNumber >= 170000 ? SQL_POSTGRES_CHECKPOINTS_NEW : SQL_POSTGRES_CHECKPOINTS_OLD
  const result = await queryable.query(statement)
  const row = result.rows[0] ?? {}
  return { timed: numberOf(row.checkpoints_timed), requested: numberOf(row.checkpoints_requested) }
}

// Queries pg_stat_statements only when the extension exists in this database, then repeats the text rule in JavaScript.
async function readStatements(queryable) {
  const available = await queryable.query(SQL_PG_STAT_STATEMENTS_AVAILABLE, ['pg_stat_statements'])
  if (!available.rows[0]?.statements_available) {
    return { statements_available: false, statements: [] }
  }
  const result = await queryable.query(SQL_TOP_STATEMENTS, [
    STATEMENT_ROW_LIMIT,
    STATEMENT_TEXT_LIMIT,
    STATEMENT_START_PATTERN,
  ])
  const statements = []
  for (const row of result.rows) {
    // review: which texts of a watched database are kept and shown, and whether values written into a statement can still be in them
    const text = keepStatementText(row.statement_text)
    if (text !== null) {
      statements.push({
        text,
        calls: numberOf(row.calls),
        mean_time_ms: numberOf(row.mean_time_ms),
        total_time_ms: numberOf(row.total_time_ms),
      })
    }
  }
  return { statements_available: true, statements }
}

// Reads the injected clock as milliseconds since the epoch.
function clockMilliseconds(clock) {
  const value = clock()
  return value instanceof Date ? value.getTime() : new Date(value).getTime()
}

// What every viewer reads when the size cannot be asked. PostgreSQL's own words may name a user, a database or a host.
export const SIZE_FAILED = "The size of the databases could not be read; the hub's log says why."

// Remembers the slow database size sum: when it was tried, the last good value (`bytes`) and whether the last try failed.
function rememberDatabaseSize() {
  let triedAt = null
  return {
    bytes: null,
    hasFailed: false,
    // Begins a try unless the last one is less than `intervalMs` ago, and says whether it did.
    beginTry(now, intervalMs) {
      const since = triedAt === null ? intervalMs : now - triedAt
      const isDue = since < 0 || since >= intervalMs // below 0: the clock was set back
      triedAt = isDue ? now : triedAt
      return isDue
    },
    keep(bytes) {
      this.bytes = bytes
      this.hasFailed = false
    },
    noteFailure() {
      this.hasFailed = true
    },
  }
}

// Asks for the database size only when its interval has passed, keeping the last good value. `sayFailure` gets PostgreSQL's words.
async function readDatabaseSize(queryable, size, now, intervalMs, sayFailure) {
  if (!size.beginTry(now, intervalMs)) {
    return
  }
  try {
    const row = (await queryable.query(SQL_POSTGRES_DATABASE_SIZE)).rows[0] ?? {}
    size.keep(numberOf(row.database_size_bytes))
  } catch (error) {
    size.noteFailure()
    sayFailure(error.message)
  }
}

// Gathers all requested PostgreSQL statistics as one JSON-serializable sample object.
async function readPostgresSample(queryable, clock, databaseSizeIntervalMs, size, noteSizeFailure) {
  const database = (await queryable.query(SQL_POSTGRES_DATABASE_STATS)).rows[0] ?? {}
  const activity = summarizeActivity((await queryable.query(SQL_POSTGRES_ACTIVITY, ['unknown', 'none', 'idle in transaction', 'active', 'client backend'])).rows)
  const locks = (await queryable.query(SQL_POSTGRES_WAITING_LOCKS)).rows[0] ?? {}
  const recovery = (await queryable.query(SQL_POSTGRES_RECOVERY)).rows[0] ?? {}
  const replication = (await queryable.query(SQL_POSTGRES_REPLICATION)).rows[0] ?? {}
  const server = (await queryable.query(SQL_POSTGRES_SERVER, ['server_version', 'server_version_num'])).rows[0] ?? {}
  const versionNumber = numberOf(server.server_version_number)
  const checkpoints = await readCheckpoints(queryable, versionNumber)
  const statementData = await readStatements(queryable)
  const age = (await queryable.query(SQL_POSTGRES_FROZEN_XID_AGE)).rows[0] ?? {}
  await readDatabaseSize(queryable, size, clockMilliseconds(clock), databaseSizeIntervalMs, noteSizeFailure)
  const blocksHit = numberOf(database.blocks_hit)
  const blocksRead = numberOf(database.blocks_read)
  const totalBlocks = blocksHit + blocksRead
  const sample = {
    commits: numberOf(database.commits),
    rollbacks: numberOf(database.rollbacks),
    cache_hit_ratio: totalBlocks > 0 ? blocksHit / totalBlocks : null,
    deadlocks: numberOf(database.deadlocks),
    temp_bytes: numberOf(database.temp_bytes),
    conflicts: numberOf(database.conflicts),
    connections: activity.connections,
    oldest_transaction_seconds: activity.oldest_transaction_seconds,
    longest_statement_seconds: activity.longest_statement_seconds,
    waiting_locks: numberOf(locks.waiting_locks),
    database_size_bytes: size.bytes,
    frozen_xid_age: numberOf(age.frozen_xid_age),
    in_recovery: Boolean(recovery.in_recovery),
    replication_lag_seconds: numberOf(replication.replication_lag_seconds),
    checkpoints,
    server: { version: String(server.server_version ?? ''), started_at: isoTime(server.postmaster_start_time) },
    ...statementData,
  }
  if (size.hasFailed) {
    sample.collector_errors = { database_size: SIZE_FAILED }
  }
  return sample
}

// Gathers one PostgreSQL sample with a fresh size cache; repeated reports use createPostgresCollector.
export function collectPostgresSample(queryable, options = {}) {
  return readPostgresSample(
    queryable,
    options.clock ?? (() => new Date()),
    options.databaseSizeIntervalMs ?? DEFAULT_DATABASE_SIZE_INTERVAL_MS,
    rememberDatabaseSize(),
    options.noteSizeFailure ?? (() => {}),
  )
}

// Creates a collector whose reports remember the last good database size and ask for it at most once per interval.
// `noteSizeFailure` gets the reason when it cannot be read, for the hub's log.
export function createPostgresCollector({
  queryable,
  clock = () => new Date(),
  databaseSizeIntervalMs = DEFAULT_DATABASE_SIZE_INTERVAL_MS,
  noteSizeFailure = () => {},
}) {
  const size = rememberDatabaseSize()
  return () => readPostgresSample(queryable, clock, databaseSizeIntervalMs, size, noteSizeFailure)
}
