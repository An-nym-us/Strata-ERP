// The question asked before edits are lost with the screen: save them, stay here or discard them.
// Screens that can hold edits sign up while shown; leaving the screen, the language, the companies
// or the session asks through here, so the same question is asked everywhere.
import { reactive } from 'vue'

import { firstInTurn } from '../shared/in-turn.js'

// The answer the question is waiting for: its function while the question is shown, else null.
export const unsavedQuestion = reactive({ answer: null })

// Asks and gives 'save', 'stay' or 'discard'.
function askUnsaved() {
  return new Promise((resolve) => {
    unsavedQuestion.answer = resolve
  })
}

// A button of the question answers it.
export function answerUnsaved(answer) {
  const settle = unsavedQuestion.answer
  unsavedQuestion.answer = null
  if (settle) {
    settle(answer)
  }
}

// The screens shown that may have edits to save: { dirty, save, beside }. `dirty` says whether there are
// unsaved edits, and `save` saves them and says whether that worked; `beside`: it stands beside the screen and is not
// drawn anew with it (debug/ViewEditor.vue).
const shown = new Set()

// A screen signs up while it is shown; gives what takes it back out (done when it unmounts).
export function registerUnsaved(dirty, save, beside = false) {
  const screen = { dirty, save, beside }
  shown.add(screen)
  return () => shown.delete(screen)
}

// Whether drawing the screen anew would lose edits.
export const unsavedOnScreen = () => [...shown].some((screen) => !screen.beside && screen.dirty())

// Asks what to do with edits and does it: save goes on only once saving worked, discard goes on,
// stay does nothing. Gives whether to go on.
export async function settleUnsaved(save) {
  const answer = await askUnsaved()
  if (answer === 'save') {
    return Boolean(await save())
  }
  return answer === 'discard'
}

// Before the screen is replaced or thrown away (logging out, changing the password, the language
// or the companies): with edits open, asks what to do with them. Gives whether to go on. `drawnAnew`: only the screen itself is
// replaced, and what stands beside it stays.
export async function leaveWithChanges(drawnAnew = false) {
  const dirty = [...shown].filter((screen) => !(drawnAnew && screen.beside) && screen.dirty())
  if (!dirty.length) {
    return true
  }
  return settleUnsaved(async () => !(await firstInTurn(dirty, async (screen) => !(await screen.save()))))
}
