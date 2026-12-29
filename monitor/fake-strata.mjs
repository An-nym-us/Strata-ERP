// A fake Strata server for demos and tests: posts contract version 1 reports like the real sender will, every second
// by default, with counts for the time since its previous report.
import { pathToFileURL } from 'node:url'

import { again } from './src/again.mjs'
import { endWithFailure, readSenderOption, sendReport, waitForSeconds } from './src/command-line.mjs'

export const DEFAULT_FAKE_URL = 'http://127.0.0.1:8790/report'
export const DEFAULT_FAKE_INTERVAL_SECONDS = 1
const USAGE = 'usage: node fake-strata.mjs --key-file <file> [--url <report-url>] [--server <name>] [--interval <seconds>] [--once] [--help]'

// Rounds a number for compact, readable fake measurements.
function rounded(value, digits = 1) {
  return Number(value.toFixed(digits))
}

// Builds one valid report whose counts and route timings describe the interval since the previous report.
export function makeFakeReport({ server = 'erp-1', startedAt = new Date(), sentAt = new Date(), sequence = 0 }) {
  const wave = Math.sin(sequence / 3)
  const routes = [
    { route: '/web/dataset/call_kw', count: 24 + Math.round(4 * wave), p50_ms: rounded(18 + wave), p95_ms: rounded(92 + (12 * wave)), p99_ms: rounded(180 + (20 * wave)) },
    { route: '/web/image', count: 5 + Math.round(wave), p50_ms: rounded(12 + (wave / 2)), p95_ms: rounded(48 + (6 * wave)), p99_ms: rounded(95 + (8 * wave)) },
    { route: '/web/login', count: 2, p50_ms: rounded(42 + wave), p95_ms: rounded(120 + (10 * wave)), p99_ms: rounded(210 + (12 * wave)) },
  ]
  const requestCount = routes.reduce((sum, route) => sum + route.count, 0)
  const totalMemory = 16 * (1024 ** 3)
  const usedMemory = Math.round(totalMemory * (0.61 + (0.025 * wave)))
  const totalDisk = 512 * (1024 ** 3)
  return {
    format: 1,
    server,
    version: '0.1.0',
    started_at: startedAt.toISOString(),
    sent_at: sentAt.toISOString(),
    host: {
      cpu_percent: rounded(34 + (8 * wave)),
      memory_used_bytes: usedMemory,
      memory_total_bytes: totalMemory,
      disk_free_bytes: totalDisk - (210 * (1024 ** 3)),
      disk_total_bytes: totalDisk,
    },
    requests: {
      count: requestCount,
      errors_4xx: 1 + (sequence % 4 === 0 ? 1 : 0),
      errors_5xx: sequence % 9 === 0 ? 1 : 0,
      by_route: routes,
    },
    sessions_open: 36 + Math.round(3 * wave),
    jobs: { queued: 1 + Math.round(wave), running: 2, failed: sequence % 6 === 0 ? 1 : 0 },
    database: { pool_in_use: 4 + Math.round(2 * wave), pool_size: 16, wait_ms_p95: rounded(8 + (3 * wave)) },
  }
}

// Reads the fake sender's URL, server name, interval and single-shot flag.
export function readFakeOptions(argumentsList) {
  const options = { url: DEFAULT_FAKE_URL, server: 'erp-1', intervalSeconds: DEFAULT_FAKE_INTERVAL_SECONDS, once: false, help: false }
  for (let index = 0; index < argumentsList.length; index += 1) {
    const argument = argumentsList[index]
    if (argument === '--help') {
      options.help = true
      continue
    }
    if (argument === '--once') {
      options.once = true
      continue
    }
    const value = argumentsList[index + 1]
    if (value === undefined || !readSenderOption(options, argument, value)) {
      throw new Error(USAGE)
    }
    index += 1
  }
  if (!options.help && !options.key) {
    throw new Error(`--key-file is required\n${USAGE}`)
  }
  return options
}

// Posts one fake report with its server's key (src/command-line.mjs).
export const sendFakeReport = sendReport

// Sends the first fake report immediately and then one every interval until interrupted; --once lets a failed send throw.
export async function runFakeStrata(options) {
  const startedAt = new Date()
  console.log(`Fake Strata "${options.server}" reporting to ${options.url} every ${options.intervalSeconds} s`)
  const send = (sentAt, sequence) => sendFakeReport(options.url, makeFakeReport({ server: options.server, startedAt, sentAt, sequence }), options.key)
  if (options.once) {
    await send(startedAt, 0)
    return
  }
  const sayFailure = (error) => console.error(`fake strata: ${error.message}`)
  await send(startedAt, 0).catch(sayFailure)
  let sequence = 1
  const timeAfterInterval = () => waitForSeconds(options.intervalSeconds).then(() => new Date())
  for await (const sentAt of again(timeAfterInterval)) {
    await send(sentAt, sequence).catch(sayFailure)
    sequence += 1
  }
}

// Runs only when invoked as the command-line program, not when imported by tests.
async function runFakeProgram() {
  try {
    const options = readFakeOptions(process.argv.slice(2))
    if (options.help) {
      console.log(USAGE)
      return
    }
    await runFakeStrata(options)
  } catch (error) {
    endWithFailure('fake strata', error)
  }
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  await runFakeProgram()
}
