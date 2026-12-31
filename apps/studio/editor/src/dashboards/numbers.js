// The numbers of one dashboard as its tiles read them, for those that are worked out of others: a tile puts what it read, and a sum gets
// what comes of it. The grid gives them to the tiles that stand on it.
import { computed, inject, provide, shallowReactive } from 'vue'

import { madeOf, summed, wordsOfSum } from './sums.js'

const NUMBERS = Symbol('the numbers of this dashboard')
const ON_ITS_WAY = { state: 'asked' } // of a tile that is there and has said nothing yet

// For the setup() of the grid; `items()`: its tiles at that moment.
export function giveNumbers(items) {
  const told = shallowReactive(new Map()) // by the ids of the tiles
  const lookedAt = shallowReactive(new Set()) // the ids of the sums somebody has scrolled to
  const needed = computed(() => new Set([...lookedAt].flatMap((id) => [...madeOf(items(), id)])))
  const sums = new Map() // each worked out once, however many others are made of it
  const tileOf = (id) => items().find((one) => one.id === id)
  const get = (id) => {
    const tile = tileOf(id)
    if (tile?.type !== 'sum') {
      return tile ? told.get(id) || ON_ITS_WAY : null
    }
    if (!sums.has(id)) {
      sums.set(id, computed(() => summed(tileOf(id), get)))
    }
    return sums.get(id).value
  }
  const numbers = {
    put: (id, said) => (said ? told.set(id, said) : told.delete(id)),
    // What the number of a tile is, or what a sum comes to (summed in sums.js); null for a tile that is not there.
    get,
    // Says that a sum is looked at: all it is made of, now or later, asks as well from then on, wherever it stands.
    need: (id) => lookedAt.add(id),
    isNeeded: (id) => needed.value.has(id),
    wordsOf: (sum) => wordsOfSum(sum, items()),
  }
  provide(NUMBERS, numbers)
}

// For the setup() of a tile. One that stands on no grid has nothing to be worked out of.
const ALONE = { put() {}, get: () => null, need() {}, isNeeded: () => false, wordsOf: () => '' }
export const useNumbers = () => inject(NUMBERS, null) || ALONE
