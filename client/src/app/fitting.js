// How many of a row's entries have room beside everything else in it: the bar's menu, a record's smart buttons. A narrow window,
// or many of them, keeps the others behind "More", so that the page is never wider than the window.
import { nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { untilGiven } from '../shared/in-turn.js'

// `bar` is the ref of the bar's element, `entries` gives the menu's entries. Gives how many are shown: all of them first, then
// as many less as it takes. It is worked out again whenever the bar or anything beside the menu has another width (a job
// begins, a company is ticked, a picture arrives), and nobody has to say which of them it was. What holds the entries has the
// class "gives-way" inside another element's row, "More" the class "in-more"; the bar's own are known by their names.
export function useFitting(bar, entries) {
  const shown = ref(entries().length)
  let turn = 0
  let held = false // the focus is in "More", which then stays as it is
  const inMore = (one) => Boolean(bar.value?.querySelector('.bar-more, .in-more')?.contains(one))
  const fit = async () => {
    turn += 1
    const mine = turn
    held = inMore(document.activeElement)
    if (!held) {
      shown.value = entries().length
    }
    await nextTick()
    await untilGiven(async () => {
      const isDone = mine !== turn || shown.value === 0 || !bar.value || bar.value.scrollWidth <= bar.value.clientWidth
      if (!isDone) {
        shown.value -= 1
        await nextTick()
      }
      return isDone
    })
  }
  // Showing all entries first takes "More" away for a moment: with the focus in it, it only gives way further, and is worked
  // out in full once the focus has gone elsewhere.
  const letGo = (event) => held && !inMore(event.relatedTarget) && fit()
  // The menu itself is left out, since it is what gives way, and the room between, since it is what is left.
  const widths = new ResizeObserver(fit)
  const measure = () => {
    widths.disconnect()
    if (bar.value) {
      widths.observe(bar.value)
      ;[...bar.value.children].filter((one) => !one.matches('.bar-menu, .bar-space, .gives-way')).forEach((one) => widths.observe(one))
    }
  }
  const parts = new MutationObserver(() => {
    measure()
    fit() // what is gone leaves room and has no width to tell of
  })
  const follow = () => {
    parts.disconnect()
    if (bar.value) {
      parts.observe(bar.value, { childList: true })
      bar.value.addEventListener('focusout', letGo)
    }
    measure()
    fit()
  }
  watch(entries, fit)
  watch(bar, follow) // it is there once somebody is logged in
  onMounted(follow)
  onBeforeUnmount(() => {
    widths.disconnect()
    parts.disconnect()
  })
  return shown
}
