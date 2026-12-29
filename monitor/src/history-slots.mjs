// How many questions about history run at once: each may look at months of samples, so one session has two at a time, as many
// as its page ever asks, and all sessions together a few.
export const HISTORY_OF_SESSION = 2
export const HISTORY_OF_ALL = 12

// Gives { take, giveBack } for sessions by their id; `take` says whether there was room.
export function createHistorySlots() {
  const running = new Map() // session id -> questions running
  let all = 0
  return {
    take(id) {
      const own = running.get(id) ?? 0
      if (own >= HISTORY_OF_SESSION || all >= HISTORY_OF_ALL) {
        return false
      }
      running.set(id, own + 1)
      all += 1
      return true
    },
    giveBack(id) {
      const left = running.get(id) - 1
      all -= 1
      if (left) {
        running.set(id, left)
      } else {
        running.delete(id)
      }
    },
  }
}
