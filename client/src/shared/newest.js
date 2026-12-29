// Of several questions asked one after the other, the newest one's answer counts: what an older one brings, and what somebody
// left meanwhile, is not taken in. Whoever takes in an answer asks isWanted() first, right before, with no waiting in between.

// The questions of one kind on one screen. `begin()` for each: it gives isWanted(), true until the next one begins or
// `leave()` says that no answer is waited for any more.
export function questions() {
  let newest = 0
  const leave = () => {
    newest += 1
  }
  return {
    leave,
    begin() {
      leave()
      const mine = newest
      return () => mine === newest
    },
  }
}
