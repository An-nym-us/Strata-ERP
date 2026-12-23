<script>
// The frame around every screen: the bar with the current app's menu, the
// language, who is logged in, and the message bar. Before anyone is logged in,
// or while the server wants a new password or two-factor login set up, its place is taken by those screens.
import { computed, onMounted, ref, watch } from 'vue'
import { useRoute, useRouter } from 'vue-router'

import { session } from '../server/api.js'
import { answerUnsaved, unsavedQuestion } from '../forms/leaving.js'
import { answer, attempt, begin, chooseTheme, logOut, menuRoute, notify, setLanguage, startPasswordChange, state } from '../shared/store.js'
import { followMenu } from '../shared/actions.js'
import { recordRoute } from '../chatter/inbox.js'
import { keepFollowing } from '../server/live.js'
import { finishSignIn, takeBroughtBack } from '../chatter/sign-in.js'
import { t } from '../shared/texts.js'
import BarJobs from '../jobs/BarJobs.vue'
import BarNotices from '../chatter/BarNotices.vue'
import BugMenu from '../debug/BugMenu.vue'
import CompanyPicker from './CompanyPicker.vue'
import DebugPanel from '../debug/DebugPanel.vue'
import JobWindow from '../jobs/JobWindow.vue'
import Login from '../people/Login.vue'
import Password from '../people/Password.vue'
import PasswordLink from '../people/PasswordLink.vue'
import TwoFactorFirst from '../people/TwoFactorFirst.vue'
import { bugEntries } from '../debug/debug-menu.js'
import { debugMode, leaveDebugMode } from '../debug/debug-mode.js'
import { bugScreen, recordOnScreen } from '../debug/debug-screen.js'

export default {
  name: 'App',
  components: { BarJobs, BarNotices, BugMenu, CompanyPicker, DebugPanel, JobWindow, Login, Password, PasswordLink, TwoFactorFirst },
  setup() {
    const route = useRoute()
    const router = useRouter()
    const problem = ref('')
    const root = computed(() => state.menus.find((menu) => String(menu.id) === String(route.query.m)) || null)
    const isCurrent = (menu) => {
      const target = menuRoute(menu, root.value.id)
      return Boolean(target) && String(target.params.action) === String(route.params.action)
    }
    const following = keepFollowing()
    let starting = false
    // Whoever runs the server comes to the databases screen first: nobody logs in there, and an app
    // screen reached from it later begins the session then.
    const beginForRoute = async () => {
      if (route.name === 'databases' || session.asked || starting) {
        return
      }
      starting = true
      try {
        await begin()
      } catch (failure) {
        if (failure.kind === 'NoDatabaseHere') {
          await router.replace({ name: 'databases' })
          return
        }
        problem.value = failure.message
      } finally {
        starting = false
      }
    }
    onMounted(() => following.start())
    onMounted(beginForRoute)
    watch(() => route.name, beginForRoute)
    // Back from a mail provider's page: ended once somebody is logged in.
    const brought = takeBroughtBack()
    const stop = watch(() => Boolean(session.user), async (inside) => {
      if (!inside || !brought) {
        return
      }
      stop()
      if (brought.problem) {
        notify(t('The provider did not sign you in: {0}', brought.problem))
        return
      }
      await attempt(async () => {
        const { told, model, id } = await finishSignIn(brought)
        await router.push(model ? recordRoute(model, id) : { name: 'preferences' })
        notify(told, 'ok', null, null, 6)
      })
    })
    const chooseLanguage = async (event) => {
      try {
        if (!(await setLanguage(event.target.value))) {
          event.target.value = session.lang
        }
      } catch (failure) {
        problem.value = failure.message
      }
    }
    const onHome = computed(() => route.name === 'home')
    const switchTheme = () => chooseTheme(session.theme === 'dark' ? 'light' : 'dark')
    const screen = computed(() => {
      if (route.name === 'databases') {
        return 'databases'
      }
      if (route.name === 'password-link') {
        return 'link' // whoever is logged in or not: choosing ends every login of the link's person
      }
      if (session.asked && !session.user) {
        return 'login'
      }
      if (session.user && (session.user.must_change_password || session.changing)) {
        return 'password'
      }
      return session.user && session.user.must_set_up_two_factor ? 'twofactor' : 'shell'
    })
    // Whoever logs in next starts at the home screen, not where this user was.
    const leave = () =>
      attempt(async () => {
        if (await logOut()) {
          await router.push({ name: 'home' })
        }
      })
    const account = () => router.push({ name: 'account' })
    const preferences = () => router.push({ name: 'preferences' })
    // An entry that runs something, goes to an address or shows a screen of the client, instead of opening records.
    const doesSomething = (menu) => Boolean(menu.action && menu.action.model !== 'ir.actions.act_window')
    // What the bug menu shows of the screen on it, and the entry whose panel is open. With debug
    // off there are no entries and nothing of the screen is read: no bug button, no request.
    const admin = computed(() => Boolean(session.user && session.user.is_admin))
    const bugMenuEntries = computed(() => {
      if (!debugMode.on) {
        return []
      }
      return bugEntries({
        model: bugScreen.model,
        viewType: bugScreen.viewType,
        actionId: bugScreen.actionId,
        record: recordOnScreen(),
        isAdmin: admin.value,
      }).map((entry) => ({ ...entry, label: t(entry.label), part: t(entry.part) }))
    })
    const debugEntry = ref(null) // { key, label, admin, screen }: the bug-menu entry whose sheet is open
    const pickBugEntry = (key) => {
      if (key === 'leave') {
        leaveDebugMode()
        return
      }
      const found = bugMenuEntries.value.find((entry) => entry.key === key)
      if (!found) {
        return
      }
      debugEntry.value = {
        key,
        label: found.label,
        admin: admin.value,
        screen: {
          model: bugScreen.model,
          viewType: bugScreen.viewType,
          viewId: bugScreen.viewId,
          actionId: bugScreen.actionId,
          fields: bugScreen.fields,
          record: recordOnScreen(),
        },
      }
    }
    const closeDebugPanel = () => {
      debugEntry.value = null
    }
    return { state, session, root, problem, onHome, screen, isCurrent, chooseLanguage, switchTheme, leave, account, preferences, startPasswordChange, answerUnsaved, unsavedQuestion, menuRoute, answer, doesSomething, followMenu, debugMode, bugMenuEntries, debugEntry, pickBugEntry, closeDebugPanel }
  },
}
</script>

<template>
<router-view v-if="screen === 'databases'"></router-view>
<div v-else-if="screen !== 'shell'" class="shell on-home entry-page">
  <Login v-if="screen === 'login'" />
  <Password v-else-if="screen === 'password'" />
  <PasswordLink v-else-if="screen === 'link'" />
  <TwoFactorFirst v-else />
</div>
<div v-else class="shell" :class="{ 'on-home': onHome }">
  <div v-if="session.pending" class="bar-progress" aria-hidden="true"></div>
  <header class="bar">
    <router-link class="bar-apps" :to="{ name: 'home' }" :title="t('Apps')" :aria-label="t('Apps')">
      <svg viewBox="0 0 18 18" width="18" height="18" aria-hidden="true"><g fill="currentColor">
        <rect x="1" y="1" width="4" height="4" rx="1"/><rect x="7" y="1" width="4" height="4" rx="1"/><rect x="13" y="1" width="4" height="4" rx="1"/>
        <rect x="1" y="7" width="4" height="4" rx="1"/><rect x="7" y="7" width="4" height="4" rx="1"/><rect x="13" y="7" width="4" height="4" rx="1"/>
        <rect x="1" y="13" width="4" height="4" rx="1"/><rect x="7" y="13" width="4" height="4" rx="1"/><rect x="13" y="13" width="4" height="4" rx="1"/>
      </g></svg>
    </router-link>
    <span v-if="!root" class="brand"><span class="brand-mark"></span>Strata</span>
    <nav v-if="root" class="bar-menu">
      <span class="bar-app">{{ root.name }}</span>
      <template v-for="menu in root.children" :key="menu.id">
        <div v-if="menu.children.length" class="bar-drop">
          <span class="bar-link">{{ menu.name }} ▾</span>
          <div class="bar-drop-list">
            <template v-for="child in menu.children" :key="child.id">
              <button v-if="doesSomething(child)" class="bar-drop-item" type="button" @click="followMenu(child.action)">{{ child.name }}</button>
              <router-link v-else-if="menuRoute(child, root.id)" class="bar-drop-item" :to="menuRoute(child, root.id)">{{ child.name }}</router-link>
            </template>
          </div>
        </div>
        <button v-else-if="doesSomething(menu)" class="bar-link" type="button" @click="followMenu(menu.action)">{{ menu.name }}</button>
        <router-link v-else-if="menuRoute(menu, root.id)" class="bar-link" :class="{ on: isCurrent(menu) }" :to="menuRoute(menu, root.id)">{{ menu.name }}</router-link>
      </template>
    </nav>
    <span class="bar-space"></span>
    <bug-menu v-if="debugMode.on" :entries="bugMenuEntries" @pick="pickBugEntry"></bug-menu>
    <span v-if="session.user && session.user.silent" class="bar-silent" :title="t('It sends no mail and starts no scheduled actions. An administrator ends that in the Settings.')">{{ t('Silent copy') }}</span>
    <bar-jobs v-if="state.ready && session.user" :key="session.user.uid"></bar-jobs>
    <bar-notices v-if="state.inbox && state.ready"></bar-notices>
    <company-picker v-if="session.user && session.user.multi_company && (session.user.companies || []).length > 1"></company-picker>
    <button class="bar-theme" type="button" :title="session.theme === 'dark' ? t('Switch to light') : t('Switch to dark')" :aria-label="session.theme === 'dark' ? t('Switch to light') : t('Switch to dark')" @click="switchTheme">{{ session.theme === 'dark' ? '☀' : '☾' }}</button>
    <label v-if="state.languages.length" class="bar-lang">
      <span class="sr">{{ t('Language') }}</span>
      <select :value="session.lang" @change="chooseLanguage">
        <option value="">en</option>
        <option v-for="lang in state.languages" :key="lang" :value="lang">{{ lang }}</option>
      </select>
    </label>
    <div v-if="session.user" class="bar-drop bar-user">
      <button class="bar-link" type="button"><face-mark :name="session.user.name" model="res.users" :id="session.user.uid"></face-mark>{{ session.user.name }} ▾</button>
      <div class="bar-drop-list">
        <button class="bar-drop-item" type="button" @click="preferences">{{ t('Preferences') }}</button>
        <button class="bar-drop-item" type="button" @click="account">{{ t('My account') }}</button>
        <button class="bar-drop-item" type="button" @click="startPasswordChange">{{ t('Change password') }}</button>
        <button class="bar-drop-item" type="button" @click="leave">{{ t('Log out') }}</button>
      </div>
    </div>
  </header>
  <debug-panel v-if="debugEntry" :entry="debugEntry" :screen="debugEntry.screen" :admin="debugEntry.admin" @close="closeDebugPanel"></debug-panel>
  <dialog-box v-if="state.question" :title="state.question.title" @close="state.question.reply(false)">
    <p>{{ state.question.text }}</p>
    <template #foot><span class="grow"></span><button v-if="!state.question.one" class="btn quiet" type="button" @click="state.question.reply(false)">{{ t('Cancel') }}</button><button v-focus class="btn" :class="state.question.hard ? 'danger' : 'primary'" type="button" @click="state.question.reply(!state.question.one)">{{ state.question.one ? t('Close') : state.question.go }}</button></template>
  </dialog-box>
  <div v-if="unsavedQuestion.answer" class="modal-back" role="dialog" aria-modal="true" :aria-label="t('Unsaved changes')">
    <div class="modal">
      <h2 class="modal-title">{{ t('Unsaved changes') }}</h2>
      <p>{{ t('Would you like to save your changes?') }}</p>
      <div class="modal-buttons">
        <button class="btn primary" type="button" v-focus @click="answerUnsaved('save')">{{ t('Save') }}</button>
        <button class="btn" type="button" @click="answerUnsaved('stay')">{{ t('Stay Here') }}</button>
        <button class="btn" type="button" @click="answerUnsaved('discard')">{{ t('Discard') }}</button>
      </div>
    </div>
  </div>
  <job-window v-if="state.job" :key="state.job" :id="state.job"></job-window>
  <transition name="fade"><file-viewer v-if="state.viewing"></file-viewer></transition>
  <div v-if="state.message" class="message" :class="state.message.kind" role="status" @click="state.message = null">{{ state.message.text }}<button v-if="state.message.also" class="message-undo" type="button" @click.stop="answer('also')">{{ state.message.also.label }}</button><button v-if="state.message.undo" class="message-undo" type="button" @click.stop="answer('undo')">{{ t('Undo') }}</button></div>
  <main class="page" :data-slide="state.slide">
    <div v-if="problem" class="empty"><p class="empty-title">{{ problem }}</p></div>
    <div v-else-if="!state.ready" class="empty">{{ t('Cooking...') }}</div>
    <router-view v-else :key="state.epoch"></router-view>
  </main>
</div>
</template>
