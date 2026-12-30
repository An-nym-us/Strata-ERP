// Work done again and again, for `for await`: the next time comes only when what the last one gave was used, so that a
// database or a hub is never asked by one loop twice at once. The loop that uses it says when it is over.
export async function *again(work) {
  for (;;) {
    yield work()
  }
}
