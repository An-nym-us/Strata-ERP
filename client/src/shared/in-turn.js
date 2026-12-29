// Work done one thing after the other: only where the order matters, or where the server is not to be asked many things at
// once. Where neither holds it is done all at once (Promise.all), which is quicker. What goes wrong with one stops the rest.

// Does `step` again and again until it says that it is over. None waits inside another, so it may go on for days.
const again = (step) =>
  new Promise((done, fail) => {
    const next = () => {
      step().then((isOver) => (isOver ? done() : next()), fail)
    }
    next()
  })

// Does `work(thing, at)` for each of `things`, and gives what each gave, in their order.
export async function inTurn(things, work) {
  const all = [...things]
  const given = []
  const step = async () => {
    if (given.length < all.length) {
      given.push(await work(all[given.length], given.length))
    }
    return given.length === all.length
  }
  await again(step)
  return given
}

// The first thing `work(thing, at)` gives that is not nothing (false, null, 0, ''); the things after it are left alone.
// Undefined when none gives anything.
export async function firstInTurn(things, work) {
  const all = [...things]
  let at = 0
  let found
  const step = async () => {
    if (at < all.length) {
      found = (await work(all[at], at)) || undefined
      at += 1
    }
    return Boolean(found) || at >= all.length
  }
  await again(step)
  return found
}

// Does `work()` until it gives something, and gives that.
export async function untilGiven(work) {
  let found = null
  await again(async () => {
    found = await work()
    return Boolean(found)
  })
  return found
}
