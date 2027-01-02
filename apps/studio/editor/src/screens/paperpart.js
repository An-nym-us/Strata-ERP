// What every panel for the picked part of a printed document begins with: the part, what it stands in, and changing it.
import { computed } from 'vue'

import { useSide } from '../kit/own-side.js'
import { withAttribute } from './changes.js'
import { isTable, keyOf, nodeAt, parentsOf } from './places.js'

export function usePaperPart() {
  const screen = useSide()
  const { documents } = screen
  const node = computed(() => screen.pickedNode())
  const tag = computed(() => node.value.tag)
  const parents = computed(() => parentsOf(screen.arch))
  // What the picked part stands in, to go on to: a list is only the table's inside.
  const holder = computed(() => {
    const above = parents.value.get(node.value)
    return above?.tag === 'list' ? parents.value.get(above) : above || null
  })
  const isColumn = computed(() => Boolean(holder.value) && isTable(holder.value))
  const field = computed(() => (tag.value === 'field' ? documents.fieldOf(node.value) : null))

  // `next`: from the changes there are and the home of the part to those wanted. What is typed letter by letter has a `key`.
  const change = (next, key = '') => {
    const { picked } = screen
    return screen.change((changes) => next(changes, picked), key && `${key} ${keyOf(picked)}`)
  }
  const shippedOf = (home, attribute) => (!home.added && nodeAt(screen.shipped, home)?.attrs[attribute]) || ''
  // The changes with this set of the part with that home.
  const withSet = (changes, home, attribute, value) => withAttribute(changes, home, attribute, value, shippedOf(home, attribute))
  const set = (attribute, value) => change((changes, picked) => withSet(changes, picked, attribute, value), attribute)

  // What an app decides after Studio is not asked here: a change of it would not be seen.
  const later = computed(() => screen.decidedAt(screen.picked))
  const isOpen = (thing) => !later.value.has(thing) && !later.value.has('gone')
  const isLabels = computed(() => Boolean(screen.arch.attrs.labels)) // the document is a sheet of labels, and no letter
  return { screen, documents, node, tag, parents, holder, isColumn, isLabels, field, change, withSet, set, isOpen }
}
