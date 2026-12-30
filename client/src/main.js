// Starts the client: the routes (home, an action with the trail of records opened in it, the
// person's own account, a screen of an app's own).
import { createApp } from 'vue'
import { createRouter, createWebHashHistory } from 'vue-router'

import AccountScreen from './people/AccountScreen.vue'
import ActionPage from './app/ActionPage.vue'
import AppsScreen from './settings/AppsScreen.vue'
import App from './app/App.vue'
import AppScreen from './app/AppScreen.vue'
import { useParts } from './parts.js'
import { applyDebugAddress, followDebugAddress } from './debug/debug-mode.js'
import HomeScreen from './app/HomeScreen.vue'
import PasswordLink from './people/PasswordLink.vue'
import PreferencesScreen from './people/PreferencesScreen.vue'
import PrintStation from './documents/PrintStation.vue'
import { keepManagerKey } from './databases/manager-key.js'
import { session } from './server/api.js'
import { followDevice } from './shared/device.js'
import { slideOf } from './shared/motion.js'
import { followBack, followRouter } from './shared/sheets.js'
import { sameQuery, withoutNames } from './shared/trail.js'
import { setTheme, startScreen, state } from './shared/store.js'
import './style.css'

keepManagerKey() // before anything is asked of the server
window.addEventListener('hashchange', () => keepManagerKey()) // the address given to a tab that shows Strata already
followBack() // before the router listens to the browser's Back itself
const history = createWebHashHistory()
const router = createRouter({
  history,
  routes: [
    { path: '/', name: 'home', component: HomeScreen },
    // trail: nothing for the list, or a record and the records reached from it (trail.js)
    { path: '/a/:action([\\w.]+)/:trail*', name: 'action', component: ActionPage },
    { path: '/account', name: 'account', component: AccountScreen },
    { path: '/apps', name: 'apps', component: AppsScreen },
    { path: '/databases', name: 'databases', component: () => import('./databases/ManagerPage.vue') }, // few ever open it: fetched then
    { path: '/preferences', name: 'preferences', component: PreferencesScreen },
    { path: '/password/:key', name: 'password-link', component: PasswordLink },
    { path: '/print-station', name: 'print-station', component: PrintStation },
    { path: '/s/:tag', name: 'app-screen', component: AppScreen }, // app-screens.js
    { path: '/:rest(.*)*', redirect: '/' },
  ],
})

followRouter(router, history)

// Before the next screen is drawn, the way it comes in: deeper from the right, back from the left. Where only the place a list
// was scrolled to changes in the address, no screen comes: the way stays, or the one shown would come in again.
router.beforeEach((to, from) => {
  const place = (query) => withoutNames(query, 'p', 'a')
  if (to.path !== from.path || !sameQuery(place(to.query), place(from.query))) {
    state.slide = slideOf(from, to)
  }
})

setTheme(session.theme) // before anything is drawn
followDevice() // what the screen is (phone, touch): before the first screen is drawn, for the styles and the screens
followDebugAddress() // the address turns debug mode on or off; this tab remembers it
router.afterEach((to, from, failure) => !failure && to.path !== from.path && startScreen())
router.afterEach(() => applyDebugAddress()) // a router-driven hash change fires no hashchange event

const app = createApp(App)
useParts(app)
app.use(router)
app.mount('#app')
