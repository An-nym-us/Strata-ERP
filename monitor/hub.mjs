// The Strata monitor hub entry point: read monitor.conf, prepare history tables, start collectors and serve the page/API.
import { once } from 'node:events'
import { readFileSync } from 'node:fs'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { resolve } from 'node:path'
import { createSecureContext } from 'node:tls'

import { endWithFailure } from './src/command-line.mjs'
import { readMonitorConfiguration } from './src/config.mjs'
import { createHistoryPools, createWatchPool, endPools } from './src/database.mjs'
import { assertSafeInterface, listeningLine } from './src/guard.mjs'
import { LEAST_PASSWORD_LENGTH, hashPassword, newRandomKey } from './src/keys.mjs'
import { createLogins } from './src/logins.mjs'
import { createMonitorHttpServer } from './src/http-server.mjs'
import { readPasswordLine } from './src/password-line.mjs'
import { startCollectorLoops, startRetentionLoop, startRollupLoop } from './src/schedulers.mjs'
import { createMonitorStore } from './src/storage.mjs'

const DEFAULT_CONFIGURATION = fileURLToPath(new URL('./monitor.conf', import.meta.url))
const USAGE = 'usage: node hub.mjs [-c <monitor.conf>] [--config <monitor.conf>] [--help]\n       node hub.mjs --new-key          a report key, for a key_file and monitor_key in strata.conf\n       node hub.mjs --hash-password    reads a password and writes the password_hash of a [viewer:<login>]'

// Reads the optional config path; the default is monitor.conf beside the hub.
function readConfigurationPath(argumentsList) {
  let configurationPath = DEFAULT_CONFIGURATION
  for (let index = 0; index < argumentsList.length; index += 1) {
    const argument = argumentsList[index]
    if (argument === '-c' || argument === '--config') {
      const value = argumentsList[index + 1]
      if (!value) {
        throw new Error(USAGE)
      }
      configurationPath = resolve(value)
      index += 1
    } else if (argument.startsWith('--config=')) {
      configurationPath = resolve(argument.slice('--config='.length))
    } else {
      throw new Error(USAGE)
    }
  }
  return configurationPath
}

// Resolves when the HTTP server is listening, or rejects with its startup error.
async function listenOn(server, port, host) {
  const listening = once(server, 'listening')
  server.listen(port, host)
  await listening
}

// Closes an HTTP server and any idle or active sockets so shutdown cannot hang on a browser keep-alive.
function closeHttpServer(server) {
  return new Promise((resolvePromise) => {
    server.close(() => resolvePromise())
    server.closeIdleConnections?.()
    server.closeAllConnections?.()
  })
}

// The certificate and key to answer with over TLS, as PEM, or null without them.
function readTls(config) {
  if (!config.tlsCertificate && !config.tlsKey) {
    return null
  }
  if (!config.tlsCertificate || !config.tlsKey) {
    throw new Error('tls_certificate and tls_key are given together')
  }
  let tls
  try {
    tls = { cert: readFileSync(config.tlsCertificate), key: readFileSync(config.tlsKey) }
  } catch {
    throw new Error('tls_certificate or tls_key cannot be read')
  }
  try {
    createSecureContext(tls)
  } catch (error) {
    throw new Error(`tls_certificate and tls_key cannot be used: ${error.message}`, { cause: error })
  }
  return tls
}

// The hub's web server as monitor.conf describes it, not listening yet; says what monitor.conf leaves out.
export function createHubServer({ config, store, tls = null, clock }) {
  const logins = createLogins({ viewers: config.viewers })
  if (!config.reportKeys.size) {
    console.log('monitor: no [server:<name>] section, so no Strata server can report')
  }
  if (!logins.any) {
    console.log('monitor: no [viewer:<login>] section, so nobody can see the page (node hub.mjs --hash-password makes a password_hash)')
  }
  const { silentAfterSeconds, reportKeys, proxies } = config
  return createMonitorHttpServer({ store, clock, silentAfterSeconds, reportKeys, logins, proxies, tls })
}

// Starts the hub and returns its running parts and an idempotent shutdown function.
export async function startHub(configurationPath) {
  const config = readMonitorConfiguration(configurationPath)
  assertSafeInterface(config)
  const tls = readTls(config)
  const pools = createHistoryPools(config)
  try {
    const store = createMonitorStore(pools)
    await store.initialize()
    const registeredAt = new Date()
    await Array.fromAsync(config.watches, (watch) => store.registerWatch(watch.name, registeredAt)) // one after the other
    const server = createHubServer({ config, store, tls })
    await listenOn(server, config.httpPort, config.httpInterface)
    const collectors = startCollectorLoops({
      watches: config.watches,
      store,
      createPool: createWatchPool,
      intervalMs: config.collectSeconds * 1000,
      databaseSizeIntervalMs: config.databaseSizeSeconds * 1000,
    })
    const rollups = startRollupLoop({ store })
    const retention = startRetentionLoop({ store, keepDays: config.keepDays, keepMegabytes: config.keepMegabytes })
    const address = server.address()
    const port = address && typeof address === 'object' ? address.port : config.httpPort
    console.log('monitor: in alpha testing; do not rely on it alone to notice that a server is down')
    console.log(listeningLine({ host: config.httpInterface, port, encrypted: Boolean(tls), proxies: config.proxies }))
    let closing = null
    return {
      config,
      server,
      pools,
      collectors,
      rollups,
      retention,
      close() {
        closing ??= (async () => {
          await collectors.stop()
          await rollups.stop()
          await retention.stop()
          await closeHttpServer(server)
          await endPools(pools)
        })()
        return closing
      },
    }
  } catch (error) {
    await endPools(pools).catch(() => {})
    throw error
  }
}

// Reads one password line from the standard input and writes its hash; the password itself is shown nowhere.
async function printPasswordHash() {
  const typed = process.stdin.isTTY
  if (typed) {
    process.stderr.write(`Password (at least ${LEAST_PASSWORD_LENGTH} characters, not shown), then Enter: `)
    process.stdin.setRawMode(true) // nothing typed is echoed
  }
  let entered
  try {
    entered = await readPasswordLine(process.stdin)
  } finally {
    if (typed) {
      process.stdin.setRawMode(false)
      process.stderr.write('\n')
    }
  }
  process.stdin.pause()
  if (entered.cancelled) {
    process.exitCode = 1 // Ctrl+C
    return
  }
  try {
    console.log(hashPassword(entered.text))
  } catch (error) {
    endWithFailure('monitor', error)
  }
}

// Runs the command-line hub and installs signal handlers that stop every loop before closing the pools.
export async function runHubProgram(argumentsList = process.argv.slice(2)) {
  if (argumentsList.includes('--help')) {
    console.log(USAGE)
    return
  }
  if (argumentsList[0] === '--new-key') {
    console.log(newRandomKey())
    return
  }
  if (argumentsList[0] === '--hash-password') {
    await printPasswordHash()
    return
  }
  let running
  try {
    running = await startHub(readConfigurationPath(argumentsList))
  } catch (error) {
    endWithFailure('monitor', error)
    return
  }
  let stopping = false
  const stop = async () => {
    if (stopping) {
      return
    }
    stopping = true
    try {
      await running.close()
    } catch (error) {
      endWithFailure('monitor: shutdown failed', error)
    }
  }
  process.once('SIGINT', () => void stop())
  process.once('SIGTERM', () => void stop())
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  await runHubProgram()
}
