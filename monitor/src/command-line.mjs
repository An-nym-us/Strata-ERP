// Shared option-value checks and interval waiting for the host agent and fake Strata sender.
import { readFileSync } from 'node:fs'

import { LEAST_KEY_LENGTH, MOST_KEY_LENGTH, isReportKey } from './keys.mjs'
import { isValidSourceName } from './names.mjs'

// The host names that mean this computer for a plain HTTP report URL, matching Strata's own sender.
const LOCAL_REPORT_HOSTS = new Set(['localhost', '127.0.0.1', '[::1]'])

// Reads an http(s) report URL and returns its normalized href; plain HTTP is allowed only for this computer.
export function readReportUrl(value) {
  const parsed = new URL(value)
  if (!['http:', 'https:'].includes(parsed.protocol)) {
    throw new Error('--url must be an http or https URL')
  }
  if (parsed.protocol === 'http:' && !LOCAL_REPORT_HOSTS.has(parsed.hostname)) {
    throw new Error('--url must use https:// except for this computer (localhost, 127.0.0.1 or [::1])')
  }
  return parsed.href
}

// Reads an explicitly supplied source/server name and enforces the contract's name rule.
export function readSourceName(value) {
  if (!isValidSourceName(value)) {
    throw new Error('--server must be 1 to 64 letters, digits, dots, underscores or hyphens, and not . or ..')
  }
  return value
}

// Reads a whole number of seconds from 1 upward.
export function readIntervalSeconds(value) {
  if (!/^\d+$/u.test(value) || Number(value) < 1 || !Number.isSafeInteger(Number(value))) {
    throw new Error('--interval must be a whole number of seconds from 1 upward')
  }
  return Number(value)
}

// Waits between reports without spinning the CPU.
export function waitForSeconds(seconds) {
  return new Promise((resolvePromise) => {
    setTimeout(resolvePromise, seconds * 1000)
  })
}

// Reads the report key from --key-file: the one line that the hub's [server:<name>] key_file holds too.
export function readKeyFile(path) {
  let line
  try {
    line = readFileSync(path, 'utf8').replace(/[\r\n]+$/u, '')
  } catch {
    throw new Error('--key-file cannot be read')
  }
  if (!isReportKey(line)) {
    throw new Error(`--key-file must hold one key of ${LEAST_KEY_LENGTH} to ${MOST_KEY_LENGTH} letters, digits or signs, no spaces`)
  }
  return line
}

// Says on the error output what stopped `program`, and lets it end with 1.
export function endWithFailure(program, error) {
  console.error(`${program}: ${error.message}`)
  process.exitCode = 1
}

// Posts one report with its server's key and treats anything other than 204 as a refused delivery.
export async function sendReport(url, report, key) {
  const response = await fetch(url, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${key}` },
    body: JSON.stringify(report),
  })
  if (response.status !== 204) {
    const words = await response.text()
    throw new Error(`report refused (${response.status}): ${words.slice(0, 200)}`)
  }
}

// Takes one of the options both senders know (--key-file, --url, --server, --interval) into `options`; false for another.
export function readSenderOption(options, argument, value) {
  if (argument === '--key-file') {
    options.key = readKeyFile(value)
  } else if (argument === '--url') {
    options.url = readReportUrl(value)
  } else if (argument === '--server') {
    options.server = readSourceName(value)
  } else if (argument === '--interval') {
    options.intervalSeconds = readIntervalSeconds(value)
  } else {
    return false
  }
  return true
}
