// What a part of a screen is given once, for as long as it is there: the model a list is of, the view it is drawn from. Whoever
// draws it makes it anew for another (a `key` that changes with it), and is told here where that was forgotten: the part would
// otherwise go on with the old one and nobody would know. What may change while the part is there is read where it is used.
import { watch } from 'vue'

// review: it throws where a `key` was forgotten, in the page of whoever uses it: whether every place that draws such a part gives
// it a key that changes with these props
// Gives those of the part's `props` that have these names.
export function givenForLife(props, ...names) {
  const given = Object.fromEntries(names.map((name) => [name, props[name]]))
  watch(
    () => names.filter((name) => props[name] !== given[name]),
    (others) => {
      if (others.length) {
        throw new Error(`A part of the screen was given another ${others.join(' and ')} and is still there: it needs a key that changes with it.`)
      }
    },
  )
  return given
}
