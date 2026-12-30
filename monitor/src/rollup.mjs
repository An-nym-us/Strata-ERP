// Rolling raw samples into 10-second and 1-minute samples: counters summed, route percentiles weighted by count,
// gauges averaged with sample weights and the newest static or cumulative PostgreSQL values kept.
export const TEN_SECOND_STEP_SECONDS = 10
export const ONE_MINUTE_STEP_SECONDS = 60
// Routes kept in a rolled-up sample, the busiest: more than the page draws (page.js), and few enough that months of them stay
// small whatever a reporter calls its routes.
export const ROLLUP_ROUTE_LIMIT = 12

const HOST_FIELDS = ['cpu_percent', 'memory_used_bytes', 'memory_total_bytes', 'disk_free_bytes', 'disk_total_bytes']
const JOB_FIELDS = ['queued', 'running', 'failed']
const DATABASE_FIELDS = ['pool_in_use', 'pool_size', 'wait_ms_p95']
const POSTGRES_LATEST_FIELDS = ['commits', 'rollbacks', 'deadlocks', 'temp_bytes', 'conflicts', 'database_size_bytes', 'frozen_xid_age', 'in_recovery', 'checkpoints', 'server', 'statements_available', 'statements', 'collector_errors']
const POSTGRES_AVERAGED_FIELDS = ['oldest_transaction_seconds', 'longest_statement_seconds', 'waiting_locks', 'replication_lag_seconds']

// The start of the step-sized bucket that contains a time in milliseconds.
export function bucketStartMilliseconds(timeMilliseconds, stepSeconds) {
  const width = stepSeconds * 1000
  return Math.floor(timeMilliseconds / width) * width
}

// Finite numbers only, so absent optional parts never become zero.
function finiteOrNull(value) {
  return typeof value === 'number' && Number.isFinite(value) ? value : null
}

// The mean of the finite numbers in a list, or null when there are none.
function meanOf(values) {
  let sum = 0
  let count = 0
  for (const value of values) {
    const number = finiteOrNull(value)
    if (number !== null) {
      sum += number
      count += 1
    }
  }
  return count ? sum / count : null
}

// The weight a rollup input contributes to one averaged field: its stored sample count, or 1 for one raw sample
// that carries the field and 0 for one that does not.
function inputWeight(sample, field, carriesValue) {
  const stored = sample?.rollup?.samples?.[field]
  if (typeof stored === 'number' && Number.isFinite(stored) && stored >= 0) {
    return stored
  }
  return carriesValue ? 1 : 0
}

// Weighted mean entries: values already averaged within a rollup input are weighted by how many samples produced them.
function weightedMean(entries) {
  let sum = 0
  let weight = 0
  for (const entry of entries) {
    const value = finiteOrNull(entry.value)
    const entryWeight = finiteOrNull(entry.weight)
    if (value !== null && entryWeight !== null && entryWeight > 0) {
      sum += value * entryWeight
      weight += entryWeight
    }
  }
  return weight > 0 ? sum / weight : null
}

// Weighted field-wise means of objects by key, returning the values and the total sample weight that carried them.
function weightedFields(samples, part, keys) {
  const entriesByKey = Object.fromEntries(keys.map((key) => [key, []]))
  let totalWeight = 0
  for (const sample of samples) {
    const object = sample?.[part]
    const present = Boolean(object && typeof object === 'object')
    const weight = inputWeight(sample, part, present)
    if (present && weight > 0) {
      totalWeight += weight
      for (const key of keys) {
        entriesByKey[key].push({ value: object[key], weight })
      }
    }
  }
  const values = {}
  for (const key of keys) {
    const mean = weightedMean(entriesByKey[key])
    if (mean !== null) {
      values[key] = mean
    }
  }
  return { values, weight: totalWeight }
}

// Weighted mean of one scalar field, returning its mean and the total weight of samples that carried it.
function weightedScalar(samples, field) {
  const entries = []
  let totalWeight = 0
  for (const sample of samples) {
    const value = finiteOrNull(sample?.[field])
    const weight = inputWeight(sample, field, value !== null)
    if (value !== null && weight > 0) {
      entries.push({ value, weight })
      totalWeight += weight
    }
  }
  return { value: weightedMean(entries), weight: totalWeight }
}

// Sums route counts and weights each route's response-time percentiles by its count. Only the busiest are kept, as many as
// one report may have, so that a server that names new routes each second cannot make its kept history grow.
function aggregateRoutes(requestsList) {
  const routes = new Map()
  for (const requests of requestsList) {
    for (const route of Array.isArray(requests.by_route) ? requests.by_route : []) {
      if (typeof route?.route !== 'string') {
        continue
      }
      const entry = routes.get(route.route) ?? { count: 0, weighted: { p50: 0, p95: 0, p99: 0 }, plain: { p50: [], p95: [], p99: [] } }
      const count = finiteOrNull(route.count) ?? 0
      entry.count += count
      for (const percentile of ['p50', 'p95', 'p99']) {
        const value = finiteOrNull(route[`${percentile}_ms`])
        if (value !== null) {
          entry.weighted[percentile] += value * count
          entry.plain[percentile].push(value)
        }
      }
      routes.set(route.route, entry)
    }
  }
  const busiest = [...routes].sort(([, left], [, right]) => right.count - left.count).slice(0, ROLLUP_ROUTE_LIMIT)
  return busiest.map(([route, entry]) => {
    const percentile = (key) => (entry.count > 0 ? entry.weighted[key] / entry.count : meanOf(entry.plain[key]) ?? 0)
    return { route, count: entry.count, p50_ms: percentile('p50'), p95_ms: percentile('p95'), p99_ms: percentile('p99') }
  })
}

// Sums request and error counts, sums the windows that carry usable rates and recomputes per-second rates from those
// rated counts and windows; counts of a report with an unknown window stay in the totals but not in the rate.
function aggregateRequests(samples) {
  const requestsList = samples.map((sample) => sample?.requests).filter((requests) => requests && typeof requests === 'object')
  if (!requestsList.length) {
    return undefined
  }
  let count = 0
  let errors4xx = 0
  let errors5xx = 0
  let ratedCount = 0
  let rated4xx = 0
  let rated5xx = 0
  let windowSeconds = 0
  for (const requests of requestsList) {
    const reportedCount = finiteOrNull(requests.count) ?? 0
    const reported4xx = finiteOrNull(requests.errors_4xx) ?? 0
    const reported5xx = finiteOrNull(requests.errors_5xx) ?? 0
    count += reportedCount
    errors4xx += reported4xx
    errors5xx += reported5xx
    const window = finiteOrNull(requests.window_seconds)
    if (window !== null && window > 0) {
      windowSeconds += window
      const rate = finiteOrNull(requests.per_second)
      ratedCount += rate === null ? reportedCount : rate * window
      const rate4xx = finiteOrNull(requests.errors_4xx_per_second)
      rated4xx += rate4xx === null ? reported4xx : rate4xx * window
      const rate5xx = finiteOrNull(requests.errors_5xx_per_second)
      rated5xx += rate5xx === null ? reported5xx : rate5xx * window
    }
  }
  const window = windowSeconds > 0 ? windowSeconds : null
  return {
    count,
    errors_4xx: errors4xx,
    errors_5xx: errors5xx,
    by_route: aggregateRoutes(requestsList),
    window_seconds: window,
    per_second: window === null ? null : ratedCount / window,
    errors_4xx_per_second: window === null ? null : rated4xx / window,
    errors_5xx_per_second: window === null ? null : rated5xx / window,
  }
}

// Rolls Strata reports: request counters summed, gauges sample-weighted averaged, optional parts kept only when
// some sample had them. The rollup metadata records how many samples shaped each average for the next rollup level.
function aggregateStrataData(samples) {
  const data = {}
  const metadata = {}
  const host = weightedFields(samples, 'host', HOST_FIELDS)
  if (Object.keys(host.values).length) {
    data.host = host.values
    metadata.host = host.weight
  }
  const requests = aggregateRequests(samples)
  if (requests) {
    data.requests = requests
  }
  const sessions = weightedScalar(samples, 'sessions_open')
  if (sessions.value !== null) {
    data.sessions_open = sessions.value
    metadata.sessions_open = sessions.weight
  }
  const jobs = weightedFields(samples, 'jobs', JOB_FIELDS)
  if (Object.keys(jobs.values).length) {
    data.jobs = jobs.values
    metadata.jobs = jobs.weight
  }
  const databases = weightedFields(samples, 'database', DATABASE_FIELDS)
  if (Object.keys(databases.values).length) {
    data.database = databases.values
    metadata.database = databases.weight
  }
  if (Object.keys(metadata).length) {
    data.rollup = { samples: metadata }
  }
  return data
}

// Averages grouped connection counts over the samples, counting an absent state as zero connections.
function meanConnectionCounts(samples, key, sampleWeight) {
  const countMaps = samples.map((sample) => sample?.connections?.[key])
  const names = new Set()
  for (const counts of countMaps) {
    if (counts && typeof counts === 'object') {
      for (const name of Object.keys(counts)) {
        names.add(name)
      }
    }
  }
  if (!names.size || sampleWeight <= 0) {
    return undefined
  }
  const result = {}
  for (const name of [...names].sort()) {
    let sum = 0
    for (let index = 0; index < samples.length; index += 1) {
      const counts = countMaps[index]
      const present = Boolean(samples[index]?.connections && typeof samples[index].connections === 'object')
      const weight = inputWeight(samples[index], 'connections', present)
      if (weight > 0) {
        sum += (finiteOrNull(counts?.[name]) ?? 0) * weight
      }
    }
    result[name] = sum / sampleWeight
  }
  return result
}

// Averages what the samples say of connections: { values, weights }, or null when none says anything.
function meanConnections(samples) {
  const isThere = (sample) => Boolean(sample?.connections && typeof sample.connections === 'object')
  const weight = samples.filter(isThere).reduce((sum, sample) => sum + Math.max(0, inputWeight(sample, 'connections', true)), 0)
  const idleEntries = samples
    .map((sample) => ({ sample, value: finiteOrNull(sample?.connections?.idle_in_transaction) }))
    .filter(({ value }) => value !== null)
    .map(({ sample, value }) => ({ value, weight: inputWeight(sample, 'idle_in_transaction', true) }))
    .filter((entry) => entry.weight > 0)
  const byState = meanConnectionCounts(samples, 'by_state', weight)
  const byWait = meanConnectionCounts(samples, 'by_wait_event_type', weight)
  const idle = weightedMean(idleEntries)
  if (!byState && !byWait && idle === null) {
    return null
  }
  return {
    values: { ...(byState && { by_state: byState }), ...(byWait && { by_wait_event_type: byWait }), ...(idle !== null && { idle_in_transaction: idle }) },
    weights: { ...(weight > 0 && { connections: weight }), ...(idle !== null && { idle_in_transaction: idleEntries.reduce((sum, entry) => sum + entry.weight, 0) }) },
  }
}

// Rolls PostgreSQL samples: gauges averaged with sample weights, cumulative counters and statement text kept from
// the newest sample. The rollup metadata carries the sample weights needed by a minute rollup built from these.
function aggregatePostgresData(samples) {
  const latest = samples[samples.length - 1] ?? {}
  const data = {}
  const metadata = {}
  for (const field of POSTGRES_LATEST_FIELDS) {
    if (Object.hasOwn(latest, field)) {
      data[field] = latest[field]
    }
  }
  const connections = meanConnections(samples)
  if (connections) {
    data.connections = connections.values
    Object.assign(metadata, connections.weights)
  }
  if (samples.some((sample) => sample && Object.hasOwn(sample, 'cache_hit_ratio'))) {
    const ratio = weightedScalar(samples, 'cache_hit_ratio')
    data.cache_hit_ratio = ratio.value
    if (ratio.value !== null) {
      metadata.cache_hit_ratio = ratio.weight
    }
  }
  for (const field of POSTGRES_AVERAGED_FIELDS) {
    const measured = weightedScalar(samples, field)
    if (measured.value !== null) {
      data[field] = measured.value
      metadata[field] = measured.weight
    }
  }
  if (Object.keys(metadata).length) {
    data.rollup = { samples: metadata }
  }
  return data
}

// Aggregates one bucket's rows, ordered by time so the newest PostgreSQL sample is the last.
export function aggregateSamples(kind, rows) {
  const samples = [...rows]
    .sort((left, right) => new Date(left.taken_at).getTime() - new Date(right.taken_at).getTime())
    .map((row) => row.data ?? {})
  if (kind === 'postgres') {
    return aggregatePostgresData(samples)
  }
  if (kind === 'strata') {
    return aggregateStrataData(samples)
  }
  throw new Error(`unknown sample kind: ${kind}`)
}

// Groups rows into aligned buckets of one step, ordered by bucket and then source so upserts are deterministic.
export function groupSamplesByBucket(rows, stepSeconds) {
  const groups = new Map()
  for (const row of rows) {
    const time = new Date(row.taken_at).getTime()
    if (!Number.isFinite(time)) {
      continue
    }
    const bucketStart = bucketStartMilliseconds(time, stepSeconds)
    const key = `${row.source}\u0000${row.kind}\u0000${bucketStart}`
    let group = groups.get(key)
    if (!group) {
      group = { source: row.source, kind: row.kind, bucketStart, samples: [] }
      groups.set(key, group)
    }
    group.samples.push(row)
  }
  return [...groups.values()].sort(
    (left, right) => left.bucketStart - right.bucketStart || left.source.localeCompare(right.source) || left.kind.localeCompare(right.kind),
  )
}
