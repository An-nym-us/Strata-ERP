<script>
// The frame around every screen: the bar with the current app's menu, the
// language, who is logged in, and the message bar. Before anyone is logged in,
// or while the server wants a new password or two-factor login set up, its place is taken by those screens.
import { computed, onMounted, ref, watch } from 'vue'
import { RouterLink, RouterView, useRoute, useRouter } from 'vue-router'

import { session } from '../server/api.js'
import { answerUnsaved, unsavedQuestion } from '../forms/leaving.js'
import { oneAtATime } from '../shared/one-at-a-time.js'
import { answer, attempt, begin, chooseTheme, logOut, menuRoute, notify, setLanguage, startPasswordChange, state, viewNews } from '../shared/store.js'
import { device } from '../shared/device.js'
import { recordRoute } from '../chatter/inbox.js'
import { keepFollowing } from '../server/live.js'
import { finishSignIn, takeBroughtBack } from '../chatter/sign-in.js'
import { t } from '../shared/texts.js'
import BarJobs from '../jobs/BarJobs.vue'
import BarNotices from '../chatter/BarNotices.vue'
import BugMenu from '../debug/BugMenu.vue'
import AboutBox from './AboutBox.vue'
import CompanyPicker from './CompanyPicker.vue'
import MenuEntry from './MenuEntry.vue'
import MenuList from './MenuList.vue'
import { openOwnScreen, screensInBar } from './app-screens.js'
import { useFitting } from './fitting.js'
import DebugPanel from '../debug/DebugPanel.vue'
import ViewEditor from '../debug/ViewEditor.vue'
import ActionWindow from './ActionWindow.vue'
import JobWindow from '../jobs/JobWindow.vue'
import LoginScreen from '../people/LoginScreen.vue'
import PasswordScreen from '../people/PasswordScreen.vue'
import PasswordLink from '../people/PasswordLink.vue'
import TwoFactorFirst from '../people/TwoFactorFirst.vue'
import { bugEntries } from '../debug/debug-menu.js'
import { debugMode, leaveDebugMode, screenChanges } from '../debug/debug-mode.js'
import { bugScreen, recordOnScreen } from '../debug/debug-screen.js'
import { useScreenEditor } from '../debug/screen-editor.js'
import { focus } from '../shared/focus.js'
import AppIcon from '../shared/AppIcon.vue'
import BarDrop from './BarDrop.vue'
import DialogBox from '../shared/DialogBox.vue'
import FaceMark from '../shared/FaceMark.vue'
import FileViewer from '../files/FileViewer.vue'
import WholeText from '../lists/WholeText.vue'

const APPS = { name: 'home' } // where every app stands

export default {
  name: 'App',
  directives: { focus },

  components: {
    AboutBox, ActionWindow, AppIcon, BarDrop, BarJobs, BarNotices, BugMenu, CompanyPicker, DebugPanel,
    DialogBox, FaceMark, FileViewer, JobWindow, LoginScreen, MenuEntry, MenuList, PasswordLink,
    PasswordScreen, RouterLink, RouterView, TwoFactorFirst, ViewEditor, WholeText,
  },

  setup(_props, { expose }) {
    expose({})
    const route = useRoute()
    const router = useRouter()
    const problem = ref('')
    const root = computed(() => state.menus.find((menu) => String(menu.id) === String(route.query.m)) || null)
    const isCurrent = (menu) => {
      const target = menuRoute(menu, root.value.id)
      return Boolean(target) && String(target.params.action) === String(route.params.action)
    }
    const following = keepFollowing(viewNews)
    // Whoever runs the server comes to the databases screen first: nobody logs in there, and an app
    // screen reached from it later begins the session then.
    const beginOnce = oneAtATime(async () => {
      try {
        await begin()
      } catch (failure) {
        if (failure.kind === 'NoDatabaseHere') {
          await router.replace({ name: 'databases' })
          return
        }
        problem.value = failure.message
      }
    })
    const beginForRoute = () => (route.name === 'databases' || session.asked ? null : beginOnce())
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
      if (brought.refused) {
        await router.push(brought.from)
        notify(t('The mail provider did not sign you in. Press the button once more to try again.')) // the application's own words, never the address's
        return
      }
      const done = await attempt(async () => {
        const { told, model, id } = await finishSignIn(brought)
        await router.push(model ? recordRoute(model, id) : { name: 'preferences' })
        notify(told, 'ok', null, null, 6)
        return true
      })
      if (!done) {
        await router.push(brought.from) // why not stands in the message bar
      }
    })
    // The choice shows the language the screens are in: it goes back when the person stayed or the server refused.
    const chooseLanguage = async ({ target }) => {
      try {
        await setLanguage(target.value)
      } catch (failure) {
        problem.value = failure.message
      }
      Object.assign(target, { value: session.lang })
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
          await router.push(APPS)
        }
      })
    const account = () => router.push({ name: 'account' })
    const preferences = () => router.push({ name: 'preferences' })
    // The app's menu on a phone: a sheet, opened from the bar at the bottom. What is chosen in it closes it.
    const menuOpen = ref(false)
    // On a computer as many of its entries as the bar has room for; the others are behind "More".
    const bar = ref(null)
    const entries = computed(() => (device.phone || !root.value ? [] : root.value.children))
    const fitting = useFitting(bar, () => entries.value)
    watch(() => route.fullPath, () => (menuOpen.value = false))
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
        changes: screenChanges.on,
      }).map((entry) => ({ ...entry, label: t(entry.label), part: t(entry.part) }))
    })
    const debugEntry = ref(null) // { key, label, admin, screen }: the bug-menu entry whose sheet is open
    const { editor, editorPart, editScreen, editSearch, showChanges } = useScreenEditor()
    const RUNS = { leave: leaveDebugMode, edit: editScreen, editsearch: editSearch, changes: () => showChanges(!screenChanges.on) }
    const pickBugEntry = (key) => {
      if (RUNS[key]) {
        RUNS[key]()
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
    const aboutOpen = ref(false)
    const ownScreens = computed(screensInBar)
    const closeDebugPanel = () => {
      debugEntry.value = null
    }
    return { APPS, aboutOpen, ownScreens, openOwnScreen, state, session, root, bar, entries, fitting, problem, onHome, screen, isCurrent, chooseLanguage, switchTheme, leave, account, preferences, startPasswordChange, answerUnsaved, unsavedQuestion, answer, device, menuOpen, debugMode, bugMenuEntries, debugEntry, pickBugEntry, closeDebugPanel, admin, editor, editorPart, screenChanges, showChanges, t }
  },
}
</script>

<template>
  <RouterView v-if="screen === 'databases'" />
  <div v-else-if="screen !== 'shell'" class="entry-page on-home shell">
    <LoginScreen v-if="screen === 'login'" />
    <PasswordScreen v-else-if="screen === 'password'" />
    <PasswordLink v-else-if="screen === 'link'" />
    <TwoFactorFirst v-else />
  </div>
  <div v-else class="shell" :class="{'on-home': onHome, 'with-editor': editor}">
    <div v-if="session.pending" class="bar-progress" aria-hidden="true" />
    <header ref="bar" class="bar">
      <RouterLink class="bar-apps" :to="APPS" :title="t('Apps')" :aria-label="t('Apps')">
        <svg viewBox="0 0 18 18" width="18" height="18" aria-hidden="true"><g fill="currentColor">
          <rect x="1" y="1" width="4" height="4" rx="1" /><rect x="7" y="1" width="4" height="4" rx="1" /><rect x="13" y="1" width="4" height="4" rx="1" />
          <rect x="1" y="7" width="4" height="4" rx="1" /><rect x="7" y="7" width="4" height="4" rx="1" /><rect x="13" y="7" width="4" height="4" rx="1" />
          <rect x="1" y="13" width="4" height="4" rx="1" /><rect x="7" y="13" width="4" height="4" rx="1" /><rect x="13" y="13" width="4" height="4" rx="1" />
        </g></svg>
      </RouterLink>
      <span v-if="!root" class="brand"><span class="brand-mark" />Strata</span>
      <nav v-if="root" class="bar-menu">
        <span class="bar-app">{{ root.name }}</span>
        <template v-for="menu in entries.slice(0, fitting)" :key="menu.id">
          <BarDrop v-if="menu.children.length">
            <template #head><span class="bar-link">{{ menu.name }} ▾</span></template>
            <MenuList :menus="menu.children" :root="root" :current="isCurrent" />
          </BarDrop>
          <MenuEntry v-else class="bar-link" :class="{on: isCurrent(menu)}" :menu="menu" :root="root" />
        </template>
        <BarDrop v-if="fitting < entries.length" class="bar-more">
          <template #head><button class="bar-link" type="button">{{ t('More') }} ▾</button></template>
          <MenuList :menus="entries.slice(fitting)" :root="root" :current="isCurrent" />
        </BarDrop>
      </nav>
      <span class="bar-space" />
      <button v-for="one in ownScreens" :key="one.tag" class="bar-own" type="button" :title="one.name" :aria-label="one.name" @click="openOwnScreen(one.tag)"><AppIcon :icon="one.icon" :name="one.name" /></button>
      <BugMenu v-if="debugMode.on" :entries="bugMenuEntries" @pick="pickBugEntry" />
      <span v-if="session.user && session.user.silent" class="bar-silent" :title="t('It sends no mail and starts no scheduled actions. An administrator ends that in the Settings.')">{{ t('Silent copy') }}</span>
      <BarJobs v-if="state.ready && session.user" :key="session.user.uid" />
      <BarNotices v-if="state.inbox && state.ready" />
      <CompanyPicker v-if="session.user && session.user.multi_company && (session.user.companies || []).length > 1" />
      <button v-if="!device.phone" class="bar-theme" type="button" :title="session.theme === 'dark' ? t('Switch to light') : t('Switch to dark')" :aria-label="session.theme === 'dark' ? t('Switch to light') : t('Switch to dark')" @click="switchTheme">{{ session.theme === 'dark' ? '☀' : '☾' }}</button>
      <label v-if="state.languages.length && !device.phone" class="bar-lang">
        <span class="sr">{{ t('Language') }}</span>
        <select :value="session.lang" @change="chooseLanguage">
          <option value="">en</option>
          <option v-for="lang in state.languages" :key="lang" :value="lang">{{ lang }}</option>
        </select>
      </label>
      <BarDrop v-if="session.user" class="bar-user" :title="session.user.name">
        <template #head><button class="bar-link" type="button" :aria-label="session.user.name"><FaceMark :id="session.user.uid" :name="session.user.name" model="res.users" /><span class="bar-user-name">{{ session.user.name }} ▾</span></button></template>
        <button class="bar-drop-item" type="button" @click="preferences">{{ t('Preferences') }}</button>
        <button class="bar-drop-item" type="button" @click="account">{{ t('My account') }}</button>
        <button v-if="device.phone" class="bar-drop-item" type="button" @click="switchTheme">{{ session.theme === 'dark' ? t('Switch to light') : t('Switch to dark') }}</button>
        <button class="bar-drop-item" type="button" @click="startPasswordChange">{{ t('Change password') }}</button>
        <button class="bar-drop-item" type="button" @click="aboutOpen = true">{{ t('About Strata') }}</button>
        <button class="bar-drop-item" type="button" @click="leave">{{ t('Log out') }}</button>
      </BarDrop>
    </header>
    <DebugPanel v-if="debugEntry" :entry="debugEntry" :screen="debugEntry.screen" :admin="debugEntry.admin" @close="closeDebugPanel" />
    <DialogBox v-if="state.question" question :title="state.question.title" @close="state.question.reply(false)">
      <p>{{ state.question.text }}</p>
      <template #foot><span class="grow" /><button v-if="!state.question.one" class="btn quiet" type="button" @click="state.question.reply(false)">{{ t('Cancel') }}</button><button v-focus class="btn" :class="state.question.hard ? 'danger' : 'primary'" type="button" @click="state.question.reply(!state.question.one)">{{ state.question.one ? t('Close') : state.question.go }}</button></template>
    </DialogBox>
    <DialogBox v-if="unsavedQuestion.answer" question middle :title="t('Unsaved changes')" @close="answerUnsaved('stay')">
      <p>{{ t('Would you like to save your changes?') }}</p>
      <template #foot>
        <span class="grow" />
        <button class="btn" type="button" @click="answerUnsaved('discard')">{{ t('Discard') }}</button>
        <button class="btn" type="button" @click="answerUnsaved('stay')">{{ t('Stay Here') }}</button>
        <button v-focus class="btn primary" type="button" @click="answerUnsaved('save')">{{ t('Save') }}</button>
      </template>
    </DialogBox>
    <AboutBox v-if="aboutOpen" @close="aboutOpen = false" />
    <ActionWindow v-if="state.window" :key="state.window.key" :shown="state.window" />
    <JobWindow v-if="state.job" :id="state.job" :key="state.job" />
    <transition name="fade"><FileViewer v-if="state.viewing" /></transition>
    <WholeText v-if="!device.phone" />
    <div v-if="state.message" class="message" :class="state.message.kind" role="status" @click="state.message = null">{{ state.message.text }}<button v-if="state.message.also" class="message-undo" type="button" @click.stop="answer('also')">{{ state.message.also.label }}</button><button v-if="state.message.undo" class="message-undo" type="button" @click.stop="answer('undo')">{{ t('Undo') }}</button></div>
    <p v-if="!screenChanges.on && admin" class="screen-note"><span>{{ t('The screens as the apps have them. Everybody else sees them as they were changed here.') }}</span><button class="btn" type="button" @click="showChanges(true)">{{ t('Show the changes') }}</button></p>
    <p v-else-if="state.trial" class="screen-note trial"><span>{{ t('Tried, not saved: nobody else sees this screen so.') }}</span></p>
    <ViewEditor v-if="editor" ref="editorPart" :key="editor.key" :screen="editor.screen" :broken="editor.broken" @close="editor = null" />
    <main class="page" :data-slide="state.slide">
      <div v-if="problem" class="empty"><p class="empty-title">{{ problem }}</p></div>
      <div v-else-if="!state.ready" class="empty">{{ t('Cooking...') }}</div>
      <RouterView v-else :key="state.epoch" />
    </main>
    <!-- A phone's one bar at the bottom: the app's menu, and what the screen puts there (LowBar.vue). -->
    <nav class="low-bar" :aria-label="t('Actions')">
      <button v-if="root && root.children.length" class="low-menu" type="button" aria-haspopup="true" :aria-expanded="menuOpen" :aria-label="t('Menu')" @click="menuOpen = true"><svg viewBox="0 0 20 20" width="22" height="22" aria-hidden="true"><path d="M3 5.500h14M3 10h14M3 14.500h9" fill="none" stroke="currentColor" stroke-width="1.800" stroke-linecap="round" /></svg></button>
      <div id="low-bar" class="low-actions" />
    </nav>
    <DialogBox v-if="device.phone && menuOpen && root" :title="root.name" @close="menuOpen = false">
      <div class="app-menu sheet-menu" @click="$event.target.closest('a, button') && (menuOpen = false)"><MenuList :menus="root.children" :root="root" :current="isCurrent" /></div>
    </DialogBox>
  </div>
</template>
