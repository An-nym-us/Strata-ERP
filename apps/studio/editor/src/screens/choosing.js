// Picking a thing from a list in the panel, which goes with that: whoever does it with the keys goes on at the heading of what was
// picked, and not at the top of the page.
import { nextTick, ref } from 'vue'

// `head`: a ref for the heading of the panel, which has to take the focus (tabindex="-1"). `choose(pick)`: does `pick`, and goes there.
export function useChoosing() {
  const head = ref(null)
  const choose = async (pick) => {
    pick()
    await nextTick()
    head.value?.focus()
  }
  return { head, choose }
}
