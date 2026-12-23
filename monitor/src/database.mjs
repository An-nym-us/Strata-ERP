// Creates the pg pools for the hub's own history database and each read-only watched PostgreSQL login.
import { readFileSync } from 'node:fs'
import pg from 'pg'

const { Pool } = pg

export const WATCH_CONNECT_TIMEOUT_MS = 5000
export const WATCH_STATEMENT_TIMEOUT_MS = 8000
export const WATCH_QUERY_TIMEOUT_MS = 8000
export const WATCH_SOCKET_TIMEOUT_MS = 9000

// Logs idle-client failures without throwing the hub process down; messages contain no configured password.
function logPoolErrors(pool, label) {
  pool.on('error', (error) => {
    console.error(`monitor: ${label} pool error: ${error.message}`)
  })
}

// A host that is this computer: a name or address of loopback, or a folder of PostgreSQL's sockets.
function isThisComputer(host) {
  return !host || host.startsWith('/') || /^(localhost|127(\.\d{1,3}){3}|::1|\[::1\])$/i.test(host)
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

// The connection settings for the monitor's history database, where the hub may create tables and write rows.
export function historyPoolOptions(config) {
  return {
    host: config.dbHost,
    port: config.dbPort,
    user: config.dbUser,
    database: config.dbName,
    password: config.dbPassword,
    ssl: encryptionFor(config.dbHost, config.dbCaFile),
    max: 4,
    connectionTimeoutMillis: 10000,
  }
}

// The connection settings for one watched PostgreSQL login, kept to one connection with timeouts below the poll interval.
export function watchPoolOptions(watch) {
  return {
    host: watch.host,
    port: watch.port,
    user: watch.user,
    database: watch.database,
    password: watch.password,
    ssl: encryptionFor(watch.host, watch.caFile),
    max: 1,
    connectionTimeoutMillis: WATCH_CONNECT_TIMEOUT_MS,
    statement_timeout: WATCH_STATEMENT_TIMEOUT_MS,
    query_timeout: WATCH_QUERY_TIMEOUT_MS,
    idleTimeoutMillis: 60000,
    application_name: 'strata_monitor',
  }
}

// Creates the history pool the hub owns and closes on shutdown.
export function createHistoryPool(config) {
  const pool = new Pool(historyPoolOptions(config))
  logPoolErrors(pool, 'history')
  return pool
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
export function createWatchPool(watch) {
  const pool = new Pool(watchPoolOptions(watch))
  logPoolErrors(pool, `watch "${watch.name}"`)
  guardWatchSockets(pool)
  return pool
}
