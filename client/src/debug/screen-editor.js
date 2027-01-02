// The editor of a screen's XML as the frame around the screens holds it: opened for the view or the search of the screen that is
// on, beside every screen until it is closed; and the way back into a screen whose changes went wrong. The editor itself is
// ViewEditor.vue.
import { onErrorCaptured, ref, watch } from 'vue'

import { leaveWithChanges } from '../forms/leaving.js'
import { attempt, loadAction, state } from '../shared/store.js'
import { screenChanges, useScreenChanges } from './debug-mode.js'
import { bugScreen } from './debug-screen.js'

const PRESSED = /event handler|runtime-[56]$/u // how Vue says, while developed and as built, that a press failed, not the drawing

export function useScreenEditor() {
  const editor = ref(null) // { key, screen: { model, view_type, view_id }, broken }, or null
  const editorPart = ref(null) // the component
  let opened = 0

  const open = async (type, viewId) => {
    const { model } = bugScreen
    if (editor.value && !(await editorPart.value.close())) {
      return
    }
    opened += 1
    Object.assign(editor, { value: { key: opened, broken: 0, screen: { model, view_type: type, ...(viewId ? { view_id: viewId } : {}) } } })
  }
  const editScreen = () => open(bugScreen.viewType, bugScreen.viewId)
  const editSearch = () => attempt(async () => open('search', bugScreen.actionId ? (await loadAction(bugScreen.actionId)).search_view_id : 0))

  // What was tried could not be drawn: it goes off the screen again, and the editor says so.
  onErrorCaptured((failure, from, during) => {
    if (!state.trial || !editor.value || PRESSED.test(during)) {
      return true
    }
    console.warn(failure) // for whoever wrote the XML
    editor.value.broken += 1
    return false
  })

  // Whether this tab's screens have what was changed of them here.
  const showChanges = async (on) => {
    if (await leaveWithChanges(true)) {
      useScreenChanges(on)
    }
  }
  watch(() => screenChanges.on, () => (state.epoch += 1))
  return { editor, editorPart, editScreen, editSearch, showChanges }
}
