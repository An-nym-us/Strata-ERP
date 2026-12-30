// Which columns of a list stand on the screen: a view writes of some that they need not (optional="show" or "hide", as in
// Odoo), and each person ticks those they want (ColumnsMenu.vue). This browser remembers it, for each list by itself. A phone
// draws cards, on which such a value comes last by itself (card-fields.js), and its sheets show every field.
import { computed, reactive } from 'vue'

import { device } from '../shared/device.js'

const KEPT = 'strata.columns' // in the browser: { the list: { the column: whether it is shown } }

function everyChoice() {
  try {
    return JSON.parse(localStorage.getItem(KEPT)) || {}
  } catch {
    return {} // something else is in its place
  }
}

// `list()`: what the choice is remembered by; `columns()`: all that the view draws (views.js, listColumns).
export function useShownColumns(list, columns) {
  const place = list()
  const ticked = reactive(new Map(Object.entries(everyChoice()[place] || {})))
  const every = computed(columns)
  const optional = computed(() => every.value.filter((column) => ['show', 'hide'].includes(column.node.attrs.optional)))
  const isShown = (column) => ticked.get(column.name) ?? column.node.attrs.optional !== 'hide'
  const shown = computed(() => (device.phone ? every.value : every.value.filter((column) => !optional.value.includes(column) || isShown(column))))
  const chosen = computed(() => optional.value.filter(isShown).map((column) => column.name))
  // The last column that is left stays: a table of none could not be brought back by looking at it.
  const toggle = (name) => {
    const column = optional.value.find((one) => one.name === name)
    if (!column || (isShown(column) && shown.value.length === 1)) {
      return
    }
    ticked.set(name, !isShown(column))
    localStorage.setItem(KEPT, JSON.stringify({ ...everyChoice(), [place]: Object.fromEntries(ticked) }))
  }
  return { shown, optional, chosen, toggle }
}
