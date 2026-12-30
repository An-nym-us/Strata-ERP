// The line password checks stand in. Each check costs a tenth of a second and 32 MiB (keys.mjs), so only a few run at once,
// beside the hub's own thread, and only so many wait: however many strangers try, reports and pages go on. Whoever waits is
// taken in turns, one network after the other, so that one that asks without pause does not keep the others out.
import { passwordMatches } from './keys.mjs'

// Two of the four threads Node has for such work; the others stay free for the hub's own.
export const CHECKS_AT_ONCE = 2
// Places in each line, and how many of them one group (a network, or a viewer's known browsers) may fill.
export const MOST_WAITING = 64
export const MOST_OF_ONE = 16
// Of so many checks one is a stranger's, however many known browsers wait.
const STRANGERS_TURN = 3

// A line whose groups take turns: Map keeps the group that waited longest without a turn in front.
// review: a group that has nobody waiting always gets a place while another group holds two.
function createLine() {
  const groups = new Map() // group -> the checks of it that wait, the oldest first
  let waiting = 0
  const remove = (group, check) => {
    const checks = groups.get(group)
    checks.splice(checks.indexOf(check), 1)
    waiting -= 1
    if (!checks.length) {
      groups.delete(group)
    }
  }
  const fullest = () => [...groups].reduce((most, one) => (one[1].length > most[1].length ? one : most))
  return {
    // Whether a check found a place; the last of the fullest group may have had to give up its own.
    enter(group, check) {
      const own = groups.get(group) ?? []
      if (own.length >= MOST_OF_ONE) {
        return false
      }
      if (waiting >= MOST_WAITING) {
        const [other, checks] = fullest()
        if (checks.length <= own.length + 1) {
          return false
        }
        const pushedOut = checks.at(-1)
        remove(other, pushedOut)
        pushedOut.done(null)
      }
      own.push(check)
      groups.set(group, own)
      waiting += 1
      return true
    },
    // The next check of the first group that `mayStart`, which then stands behind the others; none: undefined.
    take(mayStart = () => true) {
      for (const [group, checks] of groups) {
        if (mayStart(group)) {
          const [check] = checks
          remove(group, check)
          if (checks.length) {
            groups.delete(group)
            groups.set(group, checks)
          }
          return check
        }
      }
      return undefined
    },
    // Forgets a check that still waits; one that runs already is not here any more, and goes on to its answer.
    leave(group, check) {
      if (groups.get(group)?.includes(check)) {
        remove(group, check)
        check.done(null)
      }
    },
  }
}

// Gives a function that checks a password in its turn: a promise of yes or no, or of null when it was not checked, because
// too many wait or `signal` said, before its turn came, that nobody waits for the answer any more. Of one that began the
// answer is told all the same: its work is done, so a wrong password counts though its sender hung up. `known` checks, of
// browsers that logged in before, have a line of their own that goes first; there the group is the login, and one check runs at a time for each.
export function createPasswordChecks({ matches = passwordMatches, atOnce = CHECKS_AT_ONCE } = {}) {
  const knownLine = createLine()
  const strangersLine = createLine()
  const knownRunning = new Set()
  let begun = 0
  const takeNext = () => {
    const known = () => knownLine.take((login) => !knownRunning.has(login))
    return (begun + 1) % STRANGERS_TURN === 0 ? strangersLine.take() ?? known() : known() ?? strangersLine.take()
  }
  // Those that run, `atOnce` of them at the most: whichever is over makes room for the next.
  const checks = {
    running: 0,
    run(check) {
      begun += 1
      checks.running += 1
      if (check.known) {
        knownRunning.add(check.group)
      }
      matches(check.password, check.stored)
        .then(check.done, check.failed)
        .finally(() => {
          checks.running -= 1
          if (check.known) {
            knownRunning.delete(check.group)
          }
          checks.startNext()
        })
    },
    startNext() {
      while (checks.running < atOnce) {
        const next = takeNext()
        if (!next) {
          return
        }
        checks.run(next)
      }
    },
  }
  return (password, stored, { known, group, signal }) =>
    new Promise((done, failed) => {
      const line = known ? knownLine : strangersLine
      const check = { password, stored, known, group, done, failed }
      if (signal?.aborted || !line.enter(group, check)) {
        done(null)
        return
      }
      signal?.addEventListener('abort', () => line.leave(group, check))
      checks.startNext()
    })
}
