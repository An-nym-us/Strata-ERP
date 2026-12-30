// Validates version 1 reports strictly before any value reaches storage or the page.
import { isValidSourceName } from './names.mjs'

export const REPORT_LIMIT_BYTES = 64 * 1024
export const REPORT_VERSION_LIMIT = 64
export const REPORT_ROUTE_LIMIT = 50

const REPORT_KEYS = new Set(['format', 'server', 'version', 'started_at', 'sent_at', 'host', 'requests', 'sessions_open', 'jobs', 'database'])
const HOST_KEYS = ['cpu_percent', 'memory_used_bytes', 'memory_total_bytes', 'disk_free_bytes', 'disk_total_bytes']
// A shared files folder may give its size as 8 EiB, more than a number holds exactly.
const DISK_KEYS = new Set(['disk_free_bytes', 'disk_total_bytes'])
const REQUEST_KEYS = ['count', 'errors_4xx', 'errors_5xx', 'by_route']
const ROUTE_KEYS = ['route', 'count', 'p50_ms', 'p95_ms', 'p99_ms']
const JOB_KEYS = ['queued', 'running', 'failed']
const DATABASE_KEYS = ['pool_in_use', 'pool_size', 'wait_ms_p95']
const ROUTE_PATTERN = /^[\x20-\x7E]{1,200}$/u
const TIME_PATTERN = /^\d{4}-\d{2}-\d{2}[Tt]\d{2}:\d{2}:\d{2}(?:\.\d{1,9})?(?:[Zz]|[+-]\d{2}:?\d{2})?$/u

// Reports whether a parsed JSON value is a plain object.
function isObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
}

// Rejects any key outside the contract at the current object depth.
function unknownKeyProblem(value, allowedKeys, where) {
  for (const key of Object.keys(value)) {
    if (!allowedKeys.has(key)) {
      return `${where} has unknown key "${key.slice(0, 80)}"`
    }
  }
  return null
}

// Checks that every listed field is present and is a number from 0 up to the largest that is still exact, so that sums of
// a day's reports stay numbers too.
function numberFieldsProblem(value, keys, where) {
  for (const key of keys) {
    if (!Object.hasOwn(value, key)) {
      return `${where}.${key} is required`
    }
    const number = value[key]
    if (typeof number !== 'number') {
      return `${where}.${key} must be a number`
    }
    if (!Number.isFinite(number)) {
      return `${where}.${key} must be finite`
    }
    if (number < 0) {
      return `${where}.${key} must not be negative`
    }
    if (number > Number.MAX_SAFE_INTEGER && !DISK_KEYS.has(key)) {
      return `${where}.${key} is too large`
    }
  }
  return null
}

// A checked report with its disk's sizes cut to the largest exact number, which every other number is held to.
export function withExactDiskSizes(report) {
  const host = { ...report.host }
  for (const key of DISK_KEYS) {
    host[key] = Math.min(host[key], Number.MAX_SAFE_INTEGER)
  }
  return { ...report, host }
}

// Checks an ISO date-time string; Date.parse alone accepts too many unrelated strings.
function timeProblem(value, where) {
  if (typeof value !== 'string' || !TIME_PATTERN.test(value) || !Number.isFinite(Date.parse(value))) {
    return `${where} must be an ISO time`
  }
  return null
}

// Validates the required host block.
function hostProblem(value) {
  if (!isObject(value)) {
    return 'host must be an object'
  }
  return unknownKeyProblem(value, new Set(HOST_KEYS), 'host') ?? numberFieldsProblem(value, HOST_KEYS, 'host')
}

// Validates one route timing row and its printable ASCII route.
function routeProblem(value, index) {
  const where = `requests.by_route[${index}]`
  if (!isObject(value)) {
    return `${where} must be an object`
  }
  const unknown = unknownKeyProblem(value, new Set(ROUTE_KEYS), where)
  if (unknown) {
    return unknown
  }
  if (!Object.hasOwn(value, 'route')) {
    return `${where}.route is required`
  }
  if (typeof value.route !== 'string' || !ROUTE_PATTERN.test(value.route)) {
    return `${where}.route must be 1 to 200 printable ASCII characters`
  }
  return numberFieldsProblem(value, ROUTE_KEYS.filter((key) => key !== 'route'), where)
}

// Validates optional request totals, errors and route rows.
function requestsProblem(value) {
  if (!isObject(value)) {
    return 'requests must be an object'
  }
  const unknown = unknownKeyProblem(value, new Set(REQUEST_KEYS), 'requests')
  if (unknown) {
    return unknown
  }
  for (const key of ['count', 'errors_4xx', 'errors_5xx', 'by_route']) {
    if (!Object.hasOwn(value, key)) {
      return `requests.${key} is required`
    }
  }
  const numbers = numberFieldsProblem(value, ['count', 'errors_4xx', 'errors_5xx'], 'requests')
  if (numbers) {
    return numbers
  }
  if (!Array.isArray(value.by_route)) {
    return 'requests.by_route must be an array'
  }
  if (value.by_route.length > REPORT_ROUTE_LIMIT) {
    return `requests.by_route must have at most ${REPORT_ROUTE_LIMIT} entries`
  }
  for (let index = 0; index < value.by_route.length; index += 1) {
    const problem = routeProblem(value.by_route[index], index)
    if (problem) {
      return problem
    }
  }
  return null
}

// Validates optional jobs and database pool objects against their exact schemas.
function shapeProblem(value, keys, where) {
  if (!isObject(value)) {
    return `${where} must be an object`
  }
  return unknownKeyProblem(value, new Set(keys), where) ?? numberFieldsProblem(value, keys, where)
}

// Whether text has a NUL or an unpaired surrogate code unit, which PostgreSQL jsonb refuses.
function hasUnstorableText(text) {
  for (let index = 0; index < text.length; index += 1) {
    const code = text.charCodeAt(index)
    if (code === 0) {
      return true
    }
    if (code >= 0xd800 && code <= 0xdbff) {
      const partner = text.charCodeAt(index + 1)
      if (!(partner >= 0xdc00 && partner <= 0xdfff)) {
        return true
      }
      index += 1
    } else if (code >= 0xdc00 && code <= 0xdfff) {
      return true
    }
  }
  return false
}

// Validates the version text the server says it has.
function versionProblem(version) {
  if (typeof version !== 'string') {
    return 'version must be a string'
  }
  if (version.length > REPORT_VERSION_LIMIT) {
    return `version must have at most ${REPORT_VERSION_LIMIT} characters`
  }
  return hasUnstorableText(version) ? 'version must not contain NUL or unpaired surrogates' : null
}

// What is wrong with each part of a report that is there, in the order they are asked; null when nothing is.
const PARTS = {
  version: versionProblem,
  sent_at: timeProblem,
  started_at: timeProblem,
  host: hostProblem,
  sessions_open: (value, key) => numberFieldsProblem({ [key]: value }, [key], '')?.replace(/^\./u, ''),
  requests: requestsProblem,
  jobs: (value, key) => shapeProblem(value, JOB_KEYS, key),
  database: (value, key) => shapeProblem(value, DATABASE_KEYS, key),
}

// Returns the first contract violation in a parsed report, or null when the report is valid.
export function reportValidationError(value) {
  if (!isObject(value)) {
    return 'report must be an object'
  }
  const unknown = unknownKeyProblem(value, REPORT_KEYS, 'report')
  if (unknown) {
    return unknown
  }
  for (const key of ['format', 'server', 'sent_at', 'host']) {
    if (!Object.hasOwn(value, key)) {
      return `${key} is required`
    }
  }
  if (value.format !== 1) {
    return 'format must be 1'
  }
  if (!isValidSourceName(value.server)) {
    return 'server must be 1 to 64 letters, digits, dots, underscores or hyphens, and not . or ..'
  }
  for (const [key, problemOf] of Object.entries(PARTS)) {
    const problem = Object.hasOwn(value, key) ? problemOf(value[key], key) : null
    if (problem) {
      return problem
    }
  }
  return null
}
