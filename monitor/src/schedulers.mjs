// Background loops: collect every watched PostgreSQL on the configured interval, write rollups every few seconds
// and prune expired samples every hour.
import { DEFAULT_COLLECT_INTERVAL_MS, watchTimeouts } from './database.mjs'
import { createNotes } from './notes.mjs'
import { DEFAULT_DATABASE_SIZE_INTERVAL_MS, createPostgresCollector } from './postgres-collector.mjs'
import { RETENTION_INTERVAL_MS, ROLLUP_INTERVAL_MS } from './storage.mjs'

export const COLLECT_INTERVAL_MS = DEFAULT_COLLECT_INTERVAL_MS
export const COLLECTOR_STOP_TIMEOUT_MS = 2000
export { RETENTION_INTERVAL_MS }
export { ROLLUP_INTERVAL_MS }

// Reads an injected clock as a fresh Date for sample timestamps.
function clockDate(clock) {
  const value = clock()
  return value instanceof Date ? value : new Date(value)
}

// Races one watched query against the collector timeout so a database that never answers cannot hold the tick.
function boundedQueryable(queryable, timeoutMs, tracker) {
  return {
    async query(statement, values) {
      tracker.begin()
      const answered = Promise.resolve().then(() => queryable.query(statement, values))
      let finished = false
      const noteFinished = () => {
        if (!finished) {
          finished = true
          tracker.end()
        }
      }
      answered.then(noteFinished, noteFinished)
      let timer
      const expired = new Promise((_resolve, reject) => {
        timer = setTimeout(() => reject(new Error(`PostgreSQL watch query timed out after ${timeoutMs} ms`)), timeoutMs)
        timer.unref?.()
      })
      try {
        return await Promise.race([answered, expired])
      } finally {
        clearTimeout(timer)
      }
    },
  }
}

// Waits no longer than timeoutMs for a promise to settle, so shutdown cannot hang on a silent database.
function settleWithin(promise, timeoutMs) {
  return new Promise((resolvePromise) => {
    const timer = setTimeout(resolvePromise, timeoutMs)
    Promise.resolve(promise).then(
      () => {
        clearTimeout(timer)
        resolvePromise()
      },
      () => {
        clearTimeout(timer)
        resolvePromise()
      },
    )
  })
}

// Creates one watch loop that skips a tick while the previous round or any query of it is still answering, so the
// same PostgreSQL never has two collection rounds at once.
function startOneCollector({ watch, createPool, store, clock, note, intervalMs, queryTimeoutMs, databaseSizeIntervalMs }) {
  const pool = createPool(watch, intervalMs)
  const state = { stopped: false, busy: false, roundDone: true, pending: 0, current: Promise.resolve(), timer: null }
  const releaseWhenIdle = () => {
    if (state.roundDone && state.pending === 0) {
      state.busy = false
    }
  }
  const tracker = {
    begin: () => {
      state.pending += 1
    },
    end: () => {
      state.pending -= 1
      releaseWhenIdle()
    },
  }
  const endRound = () => {
    state.roundDone = true
    releaseWhenIdle()
  }
  const queryable = boundedQueryable(pool, queryTimeoutMs, tracker)
  const noteSizeFailure = (reason) => note(`${watch.name} size`, `PostgreSQL watch "${watch.name}" could not read the size of the databases: ${reason}`)
  const collectSample = createPostgresCollector({ queryable, clock, databaseSizeIntervalMs, noteSizeFailure })
  const runRound = () => {
    if (state.stopped || state.busy) {
      return
    }
    state.busy = true
    state.roundDone = false
    state.current = (async () => {
      try {
        const data = await collectSample()
        if (!state.stopped) {
          await store.recordWatchSample(watch.name, data, clockDate(clock))
        }
      } catch (error) {
        if (!state.stopped) {
          note(watch.name, `PostgreSQL watch "${watch.name}" failed: ${error.message}`)
        }
      } finally {
        endRound()
      }
    })()
  }
  state.timer = setInterval(runRound, intervalMs)
  runRound()
  return { pool, state }
}

// Starts all watched PostgreSQL collectors immediately and then on the fixed interval.
export function startCollectorLoops({
  watches,
  createPool,
  store,
  clock = () => new Date(),
  log = console.error,
  intervalMs = COLLECT_INTERVAL_MS,
  queryTimeoutMs = watchTimeouts(intervalMs).queryTimeoutMs,
  databaseSizeIntervalMs = DEFAULT_DATABASE_SIZE_INTERVAL_MS,
  stopTimeoutMs = Math.max(1, Math.min(COLLECTOR_STOP_TIMEOUT_MS, intervalMs)),
}) {
  const note = createNotes({ say: log })
  const collectors = watches.map((watch) =>
    startOneCollector({ watch, createPool, store, clock, note, intervalMs, queryTimeoutMs, databaseSizeIntervalMs }),
  )
  return {
    async stop() {
      for (const collector of collectors) {
        collector.state.stopped = true
        clearInterval(collector.state.timer)
      }
      const deadline = Date.now() + stopTimeoutMs
      const remaining = () => Math.max(0, deadline - Date.now())
      await settleWithin(Promise.allSettled(collectors.map((collector) => collector.state.current)), remaining())
      await settleWithin(Promise.allSettled(collectors.map((collector) => collector.pool.end())), remaining())
    },
  }
}

// Writes completed 10-second and one-minute rollups immediately and then every ROLLUP_INTERVAL_MS.
export function startRollupLoop({
  store,
  clock = () => new Date(),
  log = console.error,
  intervalMs = ROLLUP_INTERVAL_MS,
}) {
  const note = createNotes({ say: log })
  const state = { stopped: false, busy: false, current: Promise.resolve(), timer: null }
  const runRollUp = () => {
    if (state.stopped || state.busy) {
      return
    }
    state.busy = true
    state.current = (async () => {
      try {
        await store.rollUp(clockDate(clock))
      } catch (error) {
        if (!state.stopped) {
          note('rollup', `sample rollup failed: ${error.message}`)
        }
      } finally {
        state.busy = false
      }
    })()
  }
  state.timer = setInterval(runRollUp, intervalMs)
  runRollUp()
  return {
    async stop() {
      state.stopped = true
      clearInterval(state.timer)
      await state.current
    },
  }
}

// Deletes samples older than keep_days, or beyond keep_megabytes of a source, in 10,000-row statements, immediately and then every hour.
export function startRetentionLoop({
  store,
  keepDays,
  keepMegabytes,
  clock = () => new Date(),
  log = console.error,
  intervalMs = RETENTION_INTERVAL_MS,
}) {
  const state = { stopped: false, busy: false, current: Promise.resolve(), timer: null }
  const runCleanup = () => {
    if (state.stopped || state.busy) {
      return
    }
    state.busy = true
    state.current = (async () => {
      try {
        const removed = await store.prune(clockDate(clock), keepDays, keepMegabytes)
        if (removed > 0 && !state.stopped) {
          log(`monitor: removed ${removed} expired samples`)
        }
      } catch (error) {
        if (!state.stopped) {
          log(`monitor: sample retention failed: ${error.message}`)
        }
      } finally {
        state.busy = false
      }
    })()
  }
  state.timer = setInterval(runCleanup, intervalMs)
  runCleanup()
  return {
    async stop() {
      state.stopped = true
      clearInterval(state.timer)
      await state.current
    },
  }
}
