// What the bug menu, and a screen of an app's own opened from here (app-screens.js), knows of the screen that is on: its model, view, action, the field
// descriptions the screen already has, and the saved record a form already holds. Screens put it
// here; the top bar's bug menu reads it. It is empty on a screen with no model.
import { onScopeDispose, reactive, watch } from 'vue'

// The one description of the current screen. `record`: null, a saved record, or a function giving
// the form's saved record now (it reads the form's live values only when the menu needs them).
export const bugScreen = reactive({
  model: '',
  viewType: '',
  viewId: 0,
  actionId: 0,
  fields: {},
  record: null,
})

// Each screen that describes itself takes the next number; only the last one may clear it when it
// goes, so a screen leaving after its successor arrived does not wipe the successor's description.
let described = 0

const emptyScreen = { model: '', viewType: '', viewId: 0, actionId: 0, fields: {}, record: null }

// A screen says what it shows (`source`: model, viewType, viewId, actionId, fields, record, or a function giving them where
// they change while it is there) and forgets it when it leaves.
export function useDebugScreen(source) {
  described += 1
  const mine = described
  const tell = (shown) => {
    if (described === mine) {
      Object.assign(bugScreen, {
        model: shown.model || '', viewType: shown.viewType || '', viewId: shown.viewId || 0, actionId: shown.actionId || 0, fields: shown.fields || {}, record: shown.record || null,
      })
    }
  }
  if (typeof source === 'function') {
    watch(source, tell, { immediate: true })
  } else {
    tell(source)
  }
  onScopeDispose(() => {
    if (described === mine) {
      Object.assign(bugScreen, emptyScreen)
    }
  })
}

// The saved record the screen's form holds now, or null: a record given directly, or what the
// form's record function gives.
export function recordOnScreen(screen = bugScreen) {
  const {record} = screen
  return typeof record === 'function' ? record() || null : record || null
}
