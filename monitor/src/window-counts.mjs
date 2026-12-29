// Counts by key, each forgotten a fixed time after its first: tries at a login, new connections, requests of a report key.
// The memory is bounded, and a full one takes no new key, so filling it frees nobody from the count they have.

// `clock` gives the time in milliseconds; at most `most` keys are kept. `milliseconds` is how long a key is counted.
export function createWindowCounts({ clock, milliseconds, most }) {
  const counts = new Map() // key -> { key, count, since }, the oldest first
  // A time to come means that the computer's clock was set back.
  const isOver = (seen, now) => now - seen.since >= milliseconds || now < seen.since
  // Forgets what is over and stops at the first that is not, so the work does not grow with the keys.
  const forgetOld = (now) => {
    for (const [key, seen] of counts) {
      if (!isOver(seen, now)) {
        return
      }
      counts.delete(key)
    }
  }
  return {
    // How much was counted, and how many seconds until it is forgotten.
    of(key) {
      const now = clock()
      const seen = counts.get(key)
      return seen && !isOver(seen, now) ? { count: seen.count, seconds: Math.ceil((seen.since + milliseconds - now) / 1000) } : { count: 0, seconds: 0 }
    },
    // Counts, and gives what it was counted in, from which takeBack takes it again; null when there is no room for the key.
    add(key, amount = 1) {
      const now = clock()
      forgetOld(now)
      let seen = counts.get(key)
      if (seen && isOver(seen, now)) {
        counts.delete(key)
        seen = undefined
      }
      if (!seen) {
        if (counts.size >= most) {
          return null
        }
        seen = { key, count: 0, since: now }
        counts.set(key, seen)
      }
      seen.count += amount
      return seen
    },
    // Takes one back from what `add` gave: the same minute's count, also when another has begun since. A key with nothing
    // left gives up its place, or what is always taken back would fill them all.
    takeBack(seen) {
      seen.count -= 1
      if (seen.count === 0 && counts.get(seen.key) === seen) {
        counts.delete(seen.key)
      }
    },
  }
}
