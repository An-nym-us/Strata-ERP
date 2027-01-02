// Records to choose from with all of them in sight (LinkChoice.vue, Many2manyCheckboxes.vue): they are read once, and only where
// they are few. Of more, nothing is drawn here: the usual box finds them by typing.
import { reactive, ref, watch } from 'vue'

import { api } from '../server/api.js'
import { questions } from '../shared/newest.js'

export const MOST_CHOICES = 30

// The records of model() that meet the conditions within(), as choices: { ready, tooMany, choices: [{ value: id, label: name }] }.
// They are read again when either says something else. Where the server refuses, `tooMany` is true as well: the usual box takes over.
export function useFewChoices(model, within) {
  const state = reactive({ ready: false, tooMany: false, choices: [] })
  const asked = questions()
  watch(() => JSON.stringify([model(), within()]), async (question) => {
    const isWanted = asked.begin()
    Object.assign(state, { ready: false, tooMany: false, choices: [] })
    const [name, domain] = JSON.parse(question)
    const found = await api.model(name, 'name_search', { name: '', domain, limit: MOST_CHOICES + 1 }).then((got) => got.result, () => null)
    if (isWanted()) {
      const tooMany = !found || found.length > MOST_CHOICES
      Object.assign(state, { ready: true, tooMany, choices: tooMany ? [] : found.map(([value, label]) => ({ value, label })) })
    }
  }, { immediate: true })
  return state
}

const controlsIn = (box) => [...(box?.querySelectorAll('input, button') || [])]

// While the choices `found` are read again they are off the page, and the keyboard's focus with them. It comes back to the choice
// with the same value once that is drawn, unless something else has it by then. box() gives the element they are drawn in.
export function useKeptFocus(found, box) {
  let kept = null
  // At once, while they are still on the page. Read again before they came back, nothing is drawn and the first value stays.
  watch(() => found.ready, () => (kept = controlsIn(box()).find((one) => one === one.ownerDocument.activeElement)?.value ?? kept), { flush: 'sync' })
  watch(() => found.ready, (ready) => {
    if (ready) {
      const same = controlsIn(box()).find((one) => one.value === kept)
      kept = null
      if (same && [undefined, null, same.ownerDocument.body].includes(same.ownerDocument.activeElement)) {
        same.focus({ preventScroll: true })
      }
    }
  }, { flush: 'post' })
}

// The records held() at any time since the choices `found` were read: one taken away by mistake is still there to be put back.
export function useHeld(found, held) {
  const seen = ref([])
  watch(() => [found.ready, held()], ([ready, ids]) => (seen.value = [...new Set([...(ready ? seen.value : []), ...ids])]), { immediate: true })
  return seen
}

// The choices, and at their end the records of `ids` that are not among them: archived ones, and those the conditions leave out.
export const withHeld = (choices, ids, nameFor) => [...choices, ...ids.filter((id) => !choices.some((choice) => choice.value === id)).map((id) => ({ value: id, label: nameFor(id) }))]
