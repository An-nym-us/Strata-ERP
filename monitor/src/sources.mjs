// Source liveness: live for 2 seconds after hearing from a source, late up to silent_after, then silent forever until removed.
export const LIVE_SECONDS = 2
export const DEFAULT_SILENT_AFTER_SECONDS = 5
// A source heard more than this ahead of now was heard while the hub's clock was wrong: when, nobody knows.
export const MOST_AHEAD_SECONDS = 5

// Reads a date value as milliseconds, returning null for a source that was never heard.
function dateInMilliseconds(value) {
  if (value === null || value === undefined) {
    return null
  }
  const milliseconds = value instanceof Date ? value.getTime() : new Date(value).getTime()
  return Number.isFinite(milliseconds) ? milliseconds : null
}

// Returns the state and whole seconds since the source last reported or answered.
export function sourceLiveness(lastSeen, now = new Date(), silentAfterSeconds = DEFAULT_SILENT_AFTER_SECONDS) {
  const seenAt = dateInMilliseconds(lastSeen)
  const nowAt = dateInMilliseconds(now)
  if (nowAt === null) {
    throw new Error('now must be a valid date')
  }
  if (seenAt === null || seenAt - nowAt > MOST_AHEAD_SECONDS * 1000) {
    return { state: 'silent', lastHeardSeconds: null }
  }
  const ageMilliseconds = Math.max(0, nowAt - seenAt)
  const state = ageMilliseconds <= LIVE_SECONDS * 1000 ? 'live' : ageMilliseconds <= silentAfterSeconds * 1000 ? 'late' : 'silent'
  return { state, lastHeardSeconds: Math.floor(ageMilliseconds / 1000) }
}

// Converts a database timestamp into an ISO string, preserving null for a source never heard.
function isoTimestamp(value) {
  if (value === null || value === undefined) {
    return null
  }
  return new Date(value).toISOString()
}

// Builds the overview rows the page and API receive from stored source rows.
export function summarizeSources(rows, now, silentAfterSeconds = DEFAULT_SILENT_AFTER_SECONDS) {
  return rows.map((row) => {
    const liveness = sourceLiveness(row.last_seen, now, silentAfterSeconds)
    return {
      name: row.name,
      kind: row.kind,
      state: liveness.state,
      first_seen: isoTimestamp(row.first_seen),
      last_seen: isoTimestamp(row.last_seen),
      last_heard_seconds: liveness.lastHeardSeconds,
      latest: row.latest_data ?? null,
      latest_at: isoTimestamp(row.latest_at),
    }
  })
}
