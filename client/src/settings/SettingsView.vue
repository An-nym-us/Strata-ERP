<script>
// The Settings screen, laid out as Odoo's: the apps down the left, each app's settings in
// blocks, a box that searches all of them, and Save and Discard on top. It draws a settings
// model's form view (<app>, <block>, <setting>): the company's (res.config.settings) or the
// person's own (res.users.settings). Values are the current company's, or the person's.
import { computed, h, onBeforeUnmount, onMounted, provide, reactive, ref } from 'vue'
import { onBeforeRouteLeave, onBeforeRouteUpdate, useRoute, useRouter } from 'vue-router'

import { api, session } from '../server/api.js'
import { debugAddress, debugMode } from '../debug/debug-mode.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import FormNode from '../forms/FormNode.vue'
import { registerUnsaved, settleUnsaved } from '../forms/leaving.js'
import { colorOf } from '../shared/appicon.js'
import { sameValue, toServer } from '../shared/format.js'
import { firstInTurn } from '../shared/in-turn.js'
import { staggerOf } from '../shared/motion.js'
import { partFor } from '../shared/own-parts.js'
import { holds } from '../views/pyexpr.js'
import { actionAddress, appIconsByName, marked, matchingSettings, settingsPages } from './settings.js'
import { attempt, flashSaved, settingsChanged, state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { routeOf, withLink } from '../shared/trail.js'
import { focus } from '../shared/focus.js'
import { givenForLife } from '../shared/for-life.js'
import AppIcon from '../shared/AppIcon.vue'
import CertificateSetting from './CertificateSetting.vue'
import DialogBox from '../shared/DialogBox.vue'
import EmailState from './EmailState.vue'
import FieldWidget from '../fields/FieldWidget.vue'
import LowBar from '../shared/LowBar.vue'
import OwnMailbox from '../chatter/OwnMailbox.vue'

// What the server sends in place of a secret that has a value, and takes back as "leave it".
const KEPT = '********'

// A text with what was typed in the search box marked in it.
const MarkedText = (props) => marked(props.text, props.typed).map((part) => (part.hit ? h('mark', { class: 'hit' }, part.text) : part.text))
MarkedText.props = ['text', 'typed']

export default {
  name: 'SettingsView',
  directives: { focus },
  components: { AppIcon, CertificateSetting, DialogBox, EmailState, FieldWidget, LowBar, MarkedText, OwnMailbox },
  // trail: the window action's, when the screen is one (the company link opens under it)
  props: { model: String, screens: Object, title: String, trail: Object },

  setup(props, { expose }) {
    expose({})
    const route = useRoute()
    const router = useRouter()
    const { model, screens } = givenForLife(props, 'model', 'screens')
    const { fields } = screens
    useDebugScreen(() => ({
      model,
      viewType: 'form',
      viewId: (screens.ids && screens.ids.form) || 0,
      actionId: Number(props.trail && props.trail.action) || 0,
      fields,
    }))
    // Settings alone offers the developer tools; Preferences, drawn from the same screen, is not it.
    const developerTools = model === 'res.config.settings'
    const pages = settingsPages(screens.form, fields)
    const names = [...new Set(pages.flatMap((page) => page.blocks.flatMap((block) => block.settings.flatMap((setting) => setting.fields))))]
    const typed = ref('')
    const chosen = ref('')
    const version = ref(0)
    const company = ref(null) // the company being worked in: { id, name, currency }
    const appIcons = ref({}) // what the settings sections' apps ship as pictures, by app name
    // A setting whose field in the view says confirm="...": turned on, that is asked before it is saved.
    const confirms = Object.fromEntries(pages.flatMap((page) => page.blocks.flatMap((block) => block.settings.flatMap((setting) => setting.nodes)))
      .filter((node) => node.tag === 'field' && node.attrs.confirm).map((node) => [node.attrs.name, node.attrs.confirm]))
    const warning = ref(null) // { text, answer }: the question of such a setting
    const askFirst = (text) => new Promise((answer) => {
      const reply = (yes) => {
        warning.value = null
        answer(yes)
      }
      warning.value = { text, answer: reply }
    })
    let original = {}

    // What the fields inside work with: the same as a record's form gives them.
    const form = reactive({
      model,
      fields,
      arch: screens.form, // the settings form's tree: a <label for="..."> finds its field's attributes there
      values: {},
      id: 0,
      locked: !screens.may.write,
      busy: true,
      touched: 0,
      lines: {},
      lineFields: {},
      tabs: {},
      setValue(name, value) {
        form.values[name] = value
        form.touched += 1
      },
      commit: () => {},
      press: () => {},
      settle: () => {},
    })
    provide('form', form)

    const changed = () => names.filter((name) => !sameValue(form.values[name], original[name], fields[name]))
    const dirty = computed(() => {
      void form.touched
      return changed().length > 0
    })
    const shown = computed(() => {
      if (typed.value.trim()) {
        return matchingSettings(pages, typed.value)
      }
      const page = pages.find((candidate) => candidate.name === (props.trail ? route.query.app : chosen.value)) || pages[0]
      return page ? [page] : []
    })
    const choose = (page) => {
      typed.value = ''
      if (props.trail) {
        router.replace({ ...route, query: { ...route.query, app: page.name } })
      } else {
        chosen.value = page.name
      }
    }

    async function load() {
      form.busy = true
      await attempt(async () => {
        const values = (await api.model(model, 'default_get', {})).values || {}
        // A linked record comes as its id: the field shows it by name.
        const nameOf = async (name) => {
          const found = (await api.model(fields[name].model, 'name_search', { name: '', domain: [['id', '=', values[name]]], limit: 1 })).result
          values[name] = { id: values[name], name: found.length ? found[0][1] : `#${values[name]}` }
        }
        await Promise.all(names.filter((key) => fields[key].type === 'many2one' && typeof values[key] === 'number').map(nameOf))
        for (const name of names) {
          if (values[name] === undefined) {
            values[name] = null
          }
        }
        original = JSON.parse(JSON.stringify(values))
        for (const key of Object.keys(form.values)) {
          delete form.values[key]
        }
        Object.assign(form.values, values)
        form.touched = 0
        version.value += 1
      })
      form.busy = false
    }

    async function save() {
      const asking = changed().filter((key) => confirms[key] && form.values[key])
      if (await firstInTurn(asking, async (name) => !(await askFirst(confirms[name])))) {
        return false
      }
      form.busy = true
      let saved = false
      await attempt(async () => {
        const values = {}
        for (const name of changed()) {
          values[name] = toServer(form.values[name], fields[name])
        }
        await api.model(model, 'call/set_values', { args: [values] })
        saved = true
        flashSaved()
        await settingsChanged() // who the person is to the server, the menus and every view may read differently now
        await load()
      })
      form.busy = false
      return saved
    }
    const discard = () => load()

    // Leaving with changes: Save, Stay here or Discard, as Odoo's settings ask.
    // Choosing another app's page stays on the screen (the address keeps its path) and asks nothing.
    const mayLeave = async (to, from) => {
      if (!dirty.value || to.path === from.path) {
        return true
      }
      return settleUnsaved(save)
    }
    onBeforeRouteLeave(mayLeave)
    onBeforeRouteUpdate(mayLeave)
    // Logging out, changing the password, the language or the companies replaces the screen
    // without the router asking: these ask about its edits through the same question.
    onBeforeUnmount(registerUnsaved(() => dirty.value, () => save()))

    // The company whose settings these are, for the Companies block and the mark on each setting kept per company.
    async function loadCompany() {
      const {user} = session
      const id = user && (user.allowed_company_ids || [])[0]
      const named = id && (user.companies || []).find((candidate) => candidate.id === id)
      if (!named) {
        return
      }
      company.value = { id, name: named.name, currency: '' }
      try {
        // asked once: the company's currency, for how amounts are written
        const got = await api.model('res.company', 'read', { ids: [id], fields: ['currency_id'] })
        const currency = got.records.length ? got.records[0].currency_id : null
        company.value = { id, name: named.name, currency: currency && typeof currency === 'object' ? currency.name : '' }
      } catch {
        // who may not read the company sees its name alone
      }
    }
    const openCompany = () => router.push(routeOf(withLink({ action: props.trail.action, record: 1, links: [] }, 'res.company', company.value.id), route.query))
    const openAction = (id) => router.push(actionAddress(id, route.query))
    const iconOf = (page) => appIcons.value[page.name] || ''

    const isCheck = (setting) => setting.fields.length === 1 && fields[setting.fields[0]].type === 'boolean' && setting.nodes.length === 1
    const isLink = (setting) => setting.actions.length > 0 && !setting.fields.length && !setting.nodes.length
    const perCompany = (setting) => Boolean(session.user && session.user.multi_company) && setting.fields.some((name) => fields[name].level === 'company')
    const isSecret = (node) => node.tag === 'field' && fields[node.attrs.name] && fields[node.attrs.name].secret
    const typeSecret = (name, event) => form.setValue(name, event.target.value === '' ? (original[name] === KEPT ? KEPT : null) : event.target.value)

    // The settings screen shows each app section with the picture the app ships, when it has one.
    async function loadIcons() {
      if (!session.user || !session.user.is_admin) {
        return
      }
      try {
        appIcons.value = appIconsByName(await api.apps())
      } catch {
        // the pictures are decoration: without them an app keeps its first letter
      }
    }

    onMounted(() => Promise.all([load(), model === 'res.config.settings' ? loadCompany() : null, model === 'res.config.settings' ? loadIcons() : null]))

    return {
      ViewNode: partFor('FormNode', FormNode),
      t,
      debugAddress,
      debugMode,
      developerTools,
      warning,
      pages, shown, typed, chosen, choose, form, fields, dirty, version, state, session, company, route, save, discard, openCompany, openAction, iconOf, isCheck, isLink, perCompany, isSecret, typeSecret, colorOf, staggerOf, holds, KEPT,
    }
  },
}
</script>

<template>
  <div class="settings-page">
    <div class="cp">
      <div class="cp-left">
        <!-- Always there, as in Odoo's settings: the two buttons never appear or move. -->
        <LowBar>
          <button class="btn primary" type="button" :disabled="form.busy || !dirty || form.locked" @click="save">{{ t('Save') }}</button>
          <button class="btn" type="button" :disabled="form.busy || !dirty" @click="discard">{{ t('Discard') }}</button>
        </LowBar>
        <h1 class="title">{{ title }}</h1>
        <span v-if="dirty" class="muted unsaved">{{ t('Unsaved changes') }}</span>
        <span v-if="state.saved && !dirty" class="saved-tick" role="status">✓ {{ t('Saved') }}</span>
      </div>
      <div class="cp-search">
        <div class="searchbox">
          <input v-model="typed" class="search" type="search" :placeholder="t('Search...')" :aria-label="t('Search...')">
        </div>
      </div>
      <div class="cp-right" />
    </div>
    <div v-if="!version" class="empty">{{ t('Cooking...') }}</div>
    <div v-else class="settings" :class="{busy: form.busy}">
      <nav v-if="pages.length > 1" class="settings-apps" :aria-label="title">
        <button v-for="(page, at) in pages" :key="page.name" type="button" class="settings-app" :class="{on: !typed.trim() && shown[0] === page}" :style="{'--i': staggerOf(at)}" @click="choose(page)">
          <AppIcon class="home-icon settings-icon" :icon="iconOf(page)" :name="page.label" />
          <span class="settings-app-name">{{ page.label }}</span>
        </button>
      </nav>
      <div class="settings-body">
        <div v-if="!shown.length" class="empty">
          <p class="empty-title">{{ t('No setting found') }}</p>
          <p class="muted">{{ t('Try another word, or clear the search.') }}</p>
        </div>
        <section v-for="page in shown" :key="`${page.name}|${typed.trim() ? 'found' : 'page'}`" class="settings-section">
          <h2 v-if="typed.trim()" class="settings-found">
            <AppIcon class="home-icon settings-icon" :icon="iconOf(page)" :name="page.label" />{{ page.label }}
          </h2>
          <div v-for="(block, blockAt) in page.blocks" :key="block.title + blockAt" class="settings-block" :style="{'--i': staggerOf(blockAt, 60)}">
            <h3 v-if="block.title" class="settings-block-title"><MarkedText :text="block.title" :typed="typed" /></h3>
            <div class="settings-grid">
              <div v-for="setting in block.settings" v-show="!holds(setting.invisible, form.values)" :key="setting.key" class="setting" :class="{check: isCheck(setting)}">
                <div v-if="isCheck(setting)" class="setting-left"><FieldWidget :node="setting.nodes[0]" /></div>
                <div class="setting-right">
                  <div v-if="setting.label && !isLink(setting)" class="setting-label">
                    <span><MarkedText :text="setting.label" :typed="typed" /></span>
                    <span v-if="perCompany(setting)" class="setting-company" :title="company ? t('Kept for {0} alone', company.name) : null">{{ company ? company.name : '' }}</span>
                  </div>
                  <div v-if="setting.help" class="muted setting-help"><MarkedText :text="setting.help" :typed="typed" /></div>
                  <div v-if="!isCheck(setting)" class="setting-fields">
                    <template v-for="(node, at) in setting.nodes" :key="at">
                      <div v-if="node.tag === 'widget' && node.attrs.name === 'res_config_company'" class="setting-company-card">
                        <template v-if="company">
                          <span class="home-icon settings-icon" :style="{background: colorOf(company.name)}">{{ company.name.slice(0, 1) }}</span>
                          <span class="setting-company-name">{{ company.name }}<small v-if="company.currency" class="muted"> · {{ company.currency }}</small></span>
                          <button v-if="trail" type="button" class="btn link" @click="openCompany">→ {{ t('Update Info') }}</button>
                        </template>
                      </div>
                      <OwnMailbox v-else-if="node.tag === 'widget' && node.attrs.name === 'own_mailbox'" />
                      <CertificateSetting v-else-if="node.tag === 'widget' && node.attrs.name === 'certificate'" />
                      <EmailState v-else-if="node.tag === 'widget' && node.attrs.name === 'email_state'" :key="version" />
                      <template v-else-if="isSecret(node)">
                        <input
                          type="password" class="f-input" autocomplete="off" :disabled="form.locked" :value="form.values[node.attrs.name] === KEPT ? '' : form.values[node.attrs.name] ?? ''"
                          :placeholder="form.values[node.attrs.name] === KEPT ? t('Kept, and never shown. Type to replace it.') : ''" @input="typeSecret(node.attrs.name, $event)"
                        >
                        <button v-if="(form.values[node.attrs.name] ?? null) !== null && !form.locked" type="button" class="btn link" @click="form.setValue(node.attrs.name, null)">{{ t('Remove') }}</button>
                      </template>
                      <component :is="ViewNode" v-else :node="node" />
                    </template>
                    <button v-for="action in setting.actions" :key="action.id" type="button" class="btn link" @click="openAction(action.id)">→ <MarkedText :text="action.label" :typed="typed" /></button>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </section>
      </div>
    </div>
    <div v-if="developerTools" class="settings-developer">
      <a class="btn link settings-developer-link" :href="debugAddress(!debugMode.on)">{{ debugMode.on ? t('Deactivate') : t('Activate the developer tools') }}</a>
    </div>
    <DialogBox v-if="warning" question middle :title="t('Are you sure?')" @close="warning.answer(false)">
      <p>{{ warning.text }}</p>
      <template #foot>
        <span class="grow" />
        <button class="btn" type="button" @click="warning.answer(true)">{{ t('Save anyway') }}</button>
        <button v-focus class="btn primary" type="button" @click="warning.answer(false)">{{ t('Cancel') }}</button>
      </template>
    </DialogBox>
  </div>
</template>
