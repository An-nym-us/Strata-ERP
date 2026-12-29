// Creates the pg pools for the hub's own history database and each read-only watched PostgreSQL login.
import { readFileSync } from 'node:fs'
import pg from 'pg'

import { createNotes } from './notes.mjs'

const { Pool } = pg

export const WATCH_CONNECT_TIMEOUT_MS = 5000
export const WATCH_STATEMENT_TIMEOUT_MS = 8000
export const WATCH_QUERY_TIMEOUT_MS = 8000
export const WATCH_SOCKET_TIMEOUT_MS = 9000
export const DEFAULT_COLLECT_INTERVAL_MS = 5000

// Timeouts for one watch query round, all strictly below the collection interval so a round settles before the
// next tick; 8 seconds remain the longest any round may wait.
export function watchTimeouts(intervalMs = DEFAULT_COLLECT_INTERVAL_MS) {
  if (!Number.isFinite(intervalMs) || intervalMs < 2) {
    throw new Error('collect interval must be at least 2 ms')
  }
  const queryLimit = Math.max(1, Math.floor(intervalMs * 0.8))
  const socketLimit = Math.max(1, Math.floor(intervalMs * 0.9))
  return {
    connectTimeoutMs: Math.max(1, Math.min(WATCH_CONNECT_TIMEOUT_MS, queryLimit)),
    statementTimeoutMs: Math.max(1, Math.min(WATCH_STATEMENT_TIMEOUT_MS, queryLimit)),
    queryTimeoutMs: Math.max(1, Math.min(WATCH_QUERY_TIMEOUT_MS, queryLimit)),
    socketTimeoutMs: Math.max(1, Math.min(WATCH_SOCKET_TIMEOUT_MS, socketLimit)),
  }
}

// Notes idle-client failures without throwing the hub process down; messages contain no configured password.
function notePoolErrors(pool, label, note) {
  pool.on('error', (error) => note(label, `${label} pool error: ${error.message}`))
}

// A host that is this computer: a name or address of loopback, or a folder of PostgreSQL's sockets. In small letters first: a
// pattern that takes capitals as well (iu) takes other scripts' too, as the long s of "localhoſt".
function isThisComputer(host) {
  return !host || host.startsWith('/') || /^(localhost|127(\.\d{1,3}){3}|::1|\[::1\])$/u.test(host.toLowerCase())
}

// How a PostgreSQL at `host` is reached: as it is on this computer; anywhere else only encrypted, its certificate checked
// against the authorities in `caFile` or the system's, so a password and what is read never cross a network in clear.
export function encryptionFor(host, caFile) {
  if (isThisComputer(host)) {
    return false
  }
  if (!caFile) {
    return { rejectUnauthorized: true }
  }
  try {
    return { rejectUnauthorized: true, ca: readFileSync(caFile, 'utf8') }
  } catch {
    throw new Error(`the authorities file ${caFile} cannot be read`)
  }
}

// The three pools on the history database and their limits. No step of storing a report takes longer than two seconds, since
// Strata gives up after five (MonitorReport.cpp); a page's question ends before it holds up the others for long; upkeep
// rolls up, prunes and removes, which may take its time.
export const HISTORY_POOLS = {
  reports: { max: 4, connectionTimeoutMillis: 2000, statement_timeout: 2000, query_timeout: 2500 },
  reading: { max: 4, connectionTimeoutMillis: 10000, statement_timeout: 10000, query_timeout: 11000 },
  upkeep: { max: 2, connectionTimeoutMillis: 10000, statement_timeout: 300000, query_timeout: 310000 },
}

// The connection settings for the monitor's history database, where the hub may create tables and write rows.
export function historyPoolOptions(config) {
  return {
    host: config.dbHost,
    port: config.dbPort,
    user: config.dbUser,
    database: config.dbName,
    password: config.dbPassword,
    ssl: encryptionFor(config.dbHost, config.dbCaFile),
  }
}

// The connection settings for one watched PostgreSQL login, kept to one connection with timeouts below the poll interval.
export function watchPoolOptions(watch, intervalMs = DEFAULT_COLLECT_INTERVAL_MS) {
  const timeouts = watchTimeouts(intervalMs)
  return {
    host: watch.host,
    port: watch.port,
    user: watch.user,
    database: watch.database,
    password: watch.password,
    ssl: encryptionFor(watch.host, watch.caFile),
    max: 1,
    connectionTimeoutMillis: timeouts.connectTimeoutMs,
    statement_timeout: timeouts.statementTimeoutMs,
    query_timeout: timeouts.queryTimeoutMs,
    idleTimeoutMillis: 60000,
    application_name: 'strata_monitor',
  }
}

// Creates the history pools the hub owns: { reports, reading, upkeep }. `say` writes to the hub's log.
export function createHistoryPools(config, say = console.error) {
  const note = createNotes({ say })
  const pools = {}
  for (const [use, limits] of Object.entries(HISTORY_POOLS)) {
    pools[use] = new Pool({ ...historyPoolOptions(config), ...limits, application_name: `strata_monitor_${use}` })
    notePoolErrors(pools[use], `history ${use}`, note)
  }
  return pools
}

// Closes the history pools at shutdown.
export function endPools(pools) {
  return Promise.all(Object.values(pools).map((pool) => pool.end()))
}

// Times out a watch socket only while its client is checked out, so a silent server cannot hold a query forever.
export function guardWatchSockets(pool, socketTimeoutMs = WATCH_SOCKET_TIMEOUT_MS) {
  pool.on('connect', (client) => {
    const stream = client.connection?.stream
    if (!stream) {
      return
    }
    stream.on('timeout', () => {
      stream.destroy(new Error('watch PostgreSQL socket timed out'))
    })
  })
  pool.on('acquire', (client) => {
    client.connection?.stream?.setTimeout(socketTimeoutMs)
  })
  pool.on('release', (error, client) => {
    if (!error) {
      client.connection?.stream?.setTimeout(0)
    }
  })
}

// Creates one lazy watch pool; its name labels errors and its credentials never appear in logs.
export function createWatchPool(watch, intervalMs = DEFAULT_COLLECT_INTERVAL_MS, say = console.error) {
  const pool = new Pool(watchPoolOptions(watch, intervalMs))
  notePoolErrors(pool, `watch "${watch.name}"`, createNotes({ say }))
  guardWatchSockets(pool, watchTimeouts(intervalMs).socketTimeoutMs)
  return pool
}
