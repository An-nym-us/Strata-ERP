// Of several questions asked one after the other, the newest one's answer counts: what an older one brings, and what somebody
// left meanwhile, is not taken in. Whoever takes in an answer asks isWanted() first, right before, with no waiting in between.

// The questions of one kind on one screen. `begin()` for each: it gives isWanted(), true until the next one begins or
// `leave()` says that no answer is waited for any more. `signal()` says the same of the newest one to the browser, which then
// lets go of the request, and the server of its work.
export function questions() {
  let newest = 0
  let waiting = new AbortController()
  const leave = () => {
    newest += 1
    waiting.abort()
    waiting = new AbortController()
  }
  return {
    leave,
    signal: () => waiting.signal,
    begin() {
      leave()
      const mine = newest
      return () => mine === newest
    },
  }
}
