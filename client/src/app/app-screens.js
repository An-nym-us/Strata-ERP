// The screens apps bring themselves (ir.client.screen): which of them have a button in the bar now, opening one, and what it
// is told. The server says which there are for the person (ServerScreens.cpp); an app's program is only fetched and started
// here, and what it asks of the server is allowed or refused there, as whatever a browser asks.
import { session } from '../server/api.js'
import { bugScreen, recordOnScreen } from '../debug/debug-screen.js'
import { registerUnsaved } from '../forms/leaving.js'
import { settingsChanged, state } from '../shared/store.js'

export const ownScreen = (tag) => state.ownScreens.find((one) => one.tag === tag) || null

// Those with a button in the bar: always there, or only while a screen shows records.
export const screensInBar = () => state.ownScreens.filter((one) => one.bar === 'always' || (one.bar === 'view' && Boolean(bugScreen.model && bugScreen.viewType)))

// review: that the address can only come from an installed app: nothing here asks that it is this server's, unlike Studio's sides.js
export const program = { load: (address) => import(/* @vite-ignore */ address) } // apart, so a test can give one

// What was on screen when an app's was opened, and where that was: null after the page was loaded anew at the app's own.
let lookedAt = null

function seenNow() {
  const record = recordOnScreen()
  return bugScreen.model ? { model: bugScreen.model, viewType: bugScreen.viewType, viewId: bugScreen.viewId, actionId: bugScreen.actionId, recordId: (record && record.id) || 0 } : null
}

// Opens an app's screen in place of the one that is on. `params`: what the action that asked for it says; `menu`: the app whose
// menu stays over it (the `m` of an address), none for a screen that comes from the bar and belongs to no app's menu.
export function openOwnScreen(tag, params = {}, menu = '') {
  lookedAt = { tag, params, seen: seenNow(), from: location.hash }
  location.hash = `#/s/${encodeURIComponent(tag)}${menu ? `?m=${encodeURIComponent(menu)}` : ''}`
}

// What the program of a screen is given (README.md, "A screen of your own"), and what ends that when it goes.
export function givenTo(screen) {
  const opened = lookedAt && lookedAt.tag === screen.tag ? lookedAt : { params: {}, seen: null, from: '#/' }
  const ending = []
  const given = {
    tag: screen.tag,
    params: opened.params || {},
    seen: opened.seen,
    from: opened.from || '#/',
    lang: session.lang,
    theme: session.theme,
    unsaved: (dirty, save) => ending.push(registerUnsaved(dirty, save)),
    leave: async (changed = false) => {
      if (changed) {
        await settingsChanged() // every view and menu is asked for anew
      }
      location.hash = opened.from || '#/'
    },
  }
  return { given, end: () => ending.splice(0).forEach((stop) => stop()) }
}
