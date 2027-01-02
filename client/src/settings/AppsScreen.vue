<script>
// The Apps screen, for who administers the database: every app whose library is in the server's
// folder, as cards. Installing, upgrading and removing happen while the server runs; the others
// wait a moment and go on. A library is never sent from here: it is put into the folder on the server.
import { computed, onMounted, reactive, ref } from 'vue'
import { useRouter } from 'vue-router'

import AppChanges from './AppChanges.vue'
import { api, session } from '../server/api.js'
import { colorOf } from '../shared/appicon.js'
import { broughtAlong, inUse, namesApp, titleOf } from './apps.js'
import { device } from '../shared/device.js'
import { staggerOf } from '../shared/motion.js'
import { appsChanged, attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import AppIcon from '../shared/AppIcon.vue'
import DialogBox from '../shared/DialogBox.vue'
import KeptData from './KeptData.vue'

export default {
  name: 'AppsScreen',
  directives: { focus },
  components: { AppChanges, AppIcon, DialogBox, KeptData },

  setup(_props, { expose }) {
    expose({})
    const apps = ref(null)
    const typed = ref('')
    const part = ref('all')
    const busy = reactive({ name: '', what: '' }) // the app being changed, and how
    const done = ref('') // the app that was just changed: its card lights up
    const asking = ref(null) // { app, what }: what is asked before it is done
    const named = ref('') // the app's name as it was typed to confirm
    const looking = ref(null) // { app, changes }: what an app changes in the others, shown
    const left = ref(null) // { app, kept }: what an app's earlier versions left, shown
    const router = useRouter()

    const byName = (list) => [...list].sort((one, other) => titleOf(one.name).localeCompare(titleOf(other.name)))
    onMounted(() => (session.user.is_admin ? attempt(async () => (apps.value = byName(await api.apps()))) : router.replace({ name: 'home' })))

    const parts = computed(() =>
      [
        ['all', t('All'), () => true],
        ['in', t('Installed'), inUse],
        ['out', t('Not installed'), (app) => !inUse(app)],
        ['newer', t('To upgrade'), (app) => Boolean(app.newer)],
      ].map(([key, label, fits]) => ({ key, label, fits, count: (apps.value || []).filter(fits).length })),
    )
    const shown = computed(() => {
      const said = typed.value.trim().toLowerCase()
      const {fits} = parts.value.find((one) => one.key === part.value)
      return (apps.value || []).filter((app) => fits(app) && `${app.name} ${titleOf(app.name)} ${app.summary || ''}`.toLowerCase().includes(said))
    })
    const look = async () => {
      busy.what = 'look'
      const got = await attempt(() => api.changeApps('look'))
      busy.what = ''
      if (got) {
        apps.value = byName(got.apps)
        notify(got.found.length ? t('Found: {0}', got.found.map(titleOf).join(', ')) : t('Nothing new in the folder.'), 'ok')
      }
    }
    // Uninstalling deletes all the app keeps: the question says what, and the app's name is typed to go on.
    const askUninstall = async (app) => {
      const got = await attempt(() => api.changeApps(`${app.name}/what_goes`))
      if (got) {
        named.value = ''
        asking.value = { app, what: 'uninstall', records: got.records }
      }
    }
    const showChanges = async (app) => {
      const got = await attempt(() => api.changeApps(`${app.name}/changes`))
      if (got) {
        looking.value = { app: app.name, changes: got }
      }
    }
    const showKept = async (app) => {
      const got = await attempt(() => api.changeApps(`${app.name}/kept`))
      if (got) {
        left.value = { app: app.name, kept: got.kept }
      }
    }
    const keptChanged = (list) => {
      left.value = null
      apps.value = byName(list)
    }
    const isNamed = computed(() => Boolean(asking.value) && namesApp(named.value, asking.value.app.name))
    const change = async (app, what) => {
      asking.value = null
      Object.assign(busy, { name: app.name, what })
      const got = await attempt(() => api.changeApps(`${app.name}/${what}`, what === 'uninstall' ? { confirm: app.name } : {}))
      if (got) {
        apps.value = byName(got.apps)
        await attempt(appsChanged)
        done.value = app.name
        notify(t({ install: '{0} is installed', upgrade: '{0} is upgraded', uninstall: '{0} is removed', run_anyway: '{0} can be installed now' }[what], titleOf(app.name)), 'ok')
      }
      Object.assign(busy, { name: '', what: '' })
    }
    const along = (app) => broughtAlong(app, apps.value).map(titleOf)
    const WORKING = { install: 'Installing...', upgrade: 'Upgrading...', uninstall: 'Removing...', run_anyway: 'Trying...' }
    const STATES = { installed: 'Installed', uninstalled: 'Not installed', off: 'Switched off', refused: 'Refused' }
    return { device, apps, typed, part, parts, busy, done, asking, named, looking, showChanges, left, showKept, keptChanged, isNamed, askUninstall, shown, look, change, along, titleOf, colorOf, staggerOf, WORKING, STATES, t }
  },
}
</script>

<template>
  <div class="apps-page">
    <div class="cp">
      <div class="cp-left"><h1 class="title">{{ t('Apps') }}</h1><button class="btn" type="button" :disabled="Boolean(busy.what)" @click="look">{{ busy.what === 'look' ? t('Looking...') : t('Look for new apps') }}</button></div>
      <div class="cp-search"><input v-model="typed" v-focus="!device.phone" class="f-input" type="search" :placeholder="t('Search...')" :aria-label="t('Search...')"></div>
      <div class="cp-right"><span class="kinds" role="radiogroup" :aria-label="t('Show')"><button v-for="one in parts" :key="one.key" class="kind word" :class="{on: part === one.key}" type="button" role="radio" :aria-checked="part === one.key" @click="part = one.key">{{ one.label }} <span class="muted">{{ one.count }}</span></button></span></div>
    </div>
    <div v-if="!apps" class="empty">{{ t('Cooking...') }}</div>
    <transition-group v-else tag="div" name="sorted" class="apps-grid" appear>
      <article v-for="(app, at) in shown" :key="`${app.name} ${app.state}`" class="app-card" :class="{busy: busy.name === app.name, done: done === app.name, refused: app.state === 'refused'}" :style="{'--i': staggerOf(at), '--own': colorOf(titleOf(app.name))}" :aria-busy="busy.name === app.name">
        <header>
          <AppIcon class="app-icon" :icon="app.icon" :name="titleOf(app.name)" />
          <div class="app-names"><h2>{{ titleOf(app.name) }}</h2><span class="muted">{{ app.name }} {{ app.version }}</span></div>
          <span class="app-state" :class="app.state">{{ t(STATES[app.state]) }}</span>
        </header>
        <p class="app-says">{{ app.state === 'refused' ? app.why : app.summary }}</p>
        <p v-if="app.state === 'uninstalled' && along(app).length" class="app-along">{{ t('Brings along: {0}', along(app).join(', ')) }}</p>
        <p v-else-if="app.state === 'installed' && app.needed_by.length" class="app-along">{{ t('Needed by: {0}', app.needed_by.map(titleOf).join(', ')) }}</p>
        <p v-else-if="app.state === 'off'" class="app-along">{{ t('Switched off on the server; it is brought back there, before the server starts.') }}</p>
        <footer>
          <span v-if="busy.name === app.name" class="app-working" role="status"><span class="app-ring" aria-hidden="true" />{{ t(WORKING[busy.what]) }}</span>
          <template v-else>
            <button v-if="app.state === 'uninstalled'" class="btn primary" type="button" :disabled="Boolean(busy.what)" @click="change(app, 'install')">{{ t('Install') }}</button>
            <button v-if="app.newer" class="btn primary" type="button" :disabled="Boolean(busy.what)" @click="change(app, 'upgrade')">{{ t('Upgrade to {0}', app.newer) }}</button>
            <button v-else-if="app.state === 'installed'" class="btn quiet" type="button" :disabled="Boolean(busy.what)" :title="t('Reads what the app ships again: its views, menus and records.')" @click="change(app, 'upgrade')">{{ t('Upgrade') }}</button>
            <button v-if="app.state === 'installed'" class="btn quiet" type="button" :disabled="Boolean(busy.what)" :title="t('The models and screens of other apps it changes, and the apps that change it.')" @click="showChanges(app)">{{ t('Changes') }}</button>
            <button v-if="app.keeps" class="btn quiet" type="button" :disabled="Boolean(busy.what)" :title="t('What earlier versions of it saved and this one does not use.')" @click="showKept(app)">{{ t('Kept data') }}</button>
            <span class="grow" />
            <button v-if="app.state === 'installed' && app.name !== 'base'" class="btn quiet" type="button" :disabled="Boolean(busy.what) || Boolean(app.needed_by.length)" :title="app.needed_by.length ? t('Needed by: {0}', app.needed_by.map(titleOf).join(', ')) : ''" @click="askUninstall(app)">{{ t('Uninstall') }}</button>
            <button v-if="app.weak" class="btn danger" type="button" :disabled="Boolean(busy.what)" @click="asking = {app, what: 'run_anyway'}">{{ t('Run it anyway') }}</button>
          </template>
        </footer>
      </article>
    </transition-group>
    <div v-if="apps && !shown.length" class="empty">{{ t('No records match.') }}</div>
    <AppChanges v-if="looking" :app="looking.app" :changes="looking.changes" @close="looking = null" />
    <KeptData v-if="left" :app="left.app" :kept="left.kept" @close="left = null" @changed="keptChanged" />
    <DialogBox v-if="asking && asking.what === 'uninstall'" question :title="t('Remove {0}?', titleOf(asking.app.name))" @close="asking = null">
      <p>{{ t('Its screens, menus and what it adds to other apps go, for everybody.') }}</p>
      <p class="goes-for-good"><b>{{ asking.records.length ? t('These records are deleted for good:') : t('It holds no records yet.') }}</b></p>
      <ul v-if="asking.records.length" class="goes-list"><li v-for="one in asking.records" :key="one.model"><b>{{ one.count.toLocaleString() }}</b> {{ one.description }}</li></ul>
      <label class="goes-name"><span>{{ t('Type {0} to go on', asking.app.name) }}</span><input id="uninstall-name" v-model="named" v-focus class="f-input" type="text" autocomplete="off" @keydown.enter="isNamed && change(asking.app, 'uninstall')"></label>
      <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="asking = null">{{ t('Cancel') }}</button><button class="btn danger" type="button" :disabled="!isNamed" @click="change(asking.app, 'uninstall')">{{ t('Uninstall and delete') }}</button></template>
    </DialogBox>
    <DialogBox v-else-if="asking" question :title="t('Run {0} anyway?', titleOf(asking.app.name))" @close="asking = null">
      <p>{{ asking.app.why }}</p>
      <p><b>{{ t('An app runs inside the server, with everything the server can reach. A mistake in this one is easier to misuse.') }}</b> {{ t('Only do this if you know who built it. The choice is for this app alone, and ends when it lacks something else.') }}</p>
      <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="asking = null">{{ t('Cancel') }}</button><button class="btn danger" type="button" @click="change(asking.app, 'run_anyway')">{{ t('Run it anyway') }}</button></template>
    </DialogBox>
  </div>
</template>
