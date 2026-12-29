// A value changed where it is shown and saved at once: the star of a card, the state of a row. It shows before the server has
// answered, so another change of the same value may come before the first is saved, and either may be refused.

// Gives `change(record, name, value, save)`, whose answer is whether `save()` kept it; a column of a board has a key and no id. Once nothing is on its way any more,
// the value a refused change left behind gives way to the one the server is known to have.
export function changesInPlace() {
  const going = new Map() // "id/name" -> { kept: what the server has, open: how many changes are on their way, refused }
  // One of the changes was answered, `done` or refused.
  const answered = (key, record, name, value, done) => {
    const one = going.get(key)
    one.open -= 1
    if (done) {
      one.kept = value
    } else {
      one.refused = true
    }
    if (one.open === 0) {
      going.delete(key)
      if (one.refused) {
        record[name] = one.kept
      }
    }
  }
  return async (record, name, value, save) => {
    const key = `${record.id ?? record.key}/${name}`
    const one = going.get(key) || { kept: record[name], open: 0, refused: false }
    going.set(key, one)
    one.open += 1
    record[name] = value
    const done = Boolean(await save())
    answered(key, record, name, value, done)
    return done
  }
}
