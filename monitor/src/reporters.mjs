// Who may report and under which names: only the names monitor.conf gives a key, `[server:<name>]` and the `databases`
// behind it. Whoever holds a key can so never make more sources than were written down, nor send more than reports hold.
import { MOST_DATABASES } from './config.mjs'
import { bearerKeyOf, keysMatch } from './keys.mjs'
import { createWindowCounts } from './window-counts.mjs'

// Requests a second one key may make for each of its names; a server sends one report a second for each.
export const REQUESTS_PER_NAME = 4
// Bytes of reports a minute for each name: sixty reports with 50 long routes have about 0.7 million.
export const BYTES_PER_NAME = 1000 * 1000
// A key's own limits are never for fewer names than a front door has databases: names that monitor.conf does not list
// report too, are refused, and must not use up what the listed ones need.
export const LEAST_NAMES_COUNTED = MOST_DATABASES + 1
// Refused names said in the log for each key, once each.
export const REFUSED_NAMES_SAID = 20
const SECOND_MS = 1000
const MINUTE_MS = 60 * 1000

// The holders of the report keys. `reportKeys` maps every name that may report to its key; servers that share one key are
// one holder. `clock` gives the time in milliseconds.
export function createReporters(reportKeys, { clock, say }) {
  const holders = []
  for (const [name, key] of reportKeys) {
    let holder = holders.find((known) => known.key === key)
    if (!holder) {
      holder = { key, names: new Set(), refused: new Set() }
      holders.push(holder)
    }
    holder.names.add(name)
  }
  const requests = createWindowCounts({ clock, milliseconds: SECOND_MS, most: holders.length })
  const bytes = createWindowCounts({ clock, milliseconds: MINUTE_MS, most: holders.length + reportKeys.size })
  const namesCounted = (holder) => Math.max(holder.names.size, LEAST_NAMES_COUNTED)
  return {
    // The holder of the key a request came with, or null. Every key is compared, whichever matches.
    holderOf(request) {
      const given = bearerKeyOf(request)
      let found = null
      for (const holder of holders) {
        if (keysMatch(holder.key, given)) {
          found = holder
        }
      }
      return found
    },
    // Counts one request of a holder, before its body is read. Gives the seconds to wait after too many, 0 for none.
    waitOf(holder) {
      const seen = bytes.of(holder)
      if (seen.count >= namesCounted(holder) * BYTES_PER_NAME) {
        return seen.seconds
      }
      return requests.add(holder).count > namesCounted(holder) * REQUESTS_PER_NAME ? 1 : 0
    },
    // Counts the bytes a holder's request had, whatever they were.
    countBytes(holder, size) {
      bytes.add(holder, size)
    },
    // Whether a holder may report under a name. Refused names are said in the hub's log, so that a database missing in
    // monitor.conf is found, but only so many, or the log could be filled.
    mayReportAs(holder, name) {
      if (holder.names.has(name)) {
        return true
      }
      if (!holder.refused.has(name) && holder.refused.size < REFUSED_NAMES_SAID) {
        holder.refused.add(name)
        const last = holder.refused.size === REFUSED_NAMES_SAID ? '; no more names of this key are said' : ''
        say(`monitor: a report as "${name}" was refused: monitor.conf does not give that name the key it came with (databases = ... under the server's section)${last}`)
      }
      return false
    },
    // Counts a name's report before it is stored. Gives the seconds to wait after too many bytes of it, 0 for none.
    waitOfName(name, size) {
      const seen = bytes.of(name)
      if (seen.count + size > BYTES_PER_NAME) {
        return seen.seconds
      }
      bytes.add(name, size)
      return 0
    },
  }
}
