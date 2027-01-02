// Studio's side for apps: those an administrator makes out of the screens there are, and entries of their own in the menu of an app
// that was installed. Neither gives anybody a right: whoever may not see what an entry opens is not sent the entry.
import { computed, markRaw, reactive } from 'vue'

import { api, session } from '@client/server/api.js'
import { notify, start, state, sure } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { useDraft } from '../kit/draft.js'
import { same } from '../kit/written.js'
import { offersOf } from '../screens/buttons.js'
import AppAbout from './AppAbout.vue'
import AppPicker from './AppPicker.vue'
import EntryEdit from './EntryEdit.vue'
import MenuCanvas from './MenuCanvas.vue'
import { pictureOf } from './drawings.js'
import { barOf, entriesOf, lineAt, lineFor, opensSomething, placed, shippedLines, siteForNew, stepSite, without } from './menu.js'
import { calledSo, deedOf, sentences } from './words.js'

const MOST = 200 // entries of Studio's in one app, as the server has it (Entries.h)

const isDashboard = (menu) => Boolean(menu.action?.tag?.startsWith('studio.dashboard.'))

export function side() {
  const call = (method, args = []) => api.call('studio.app', [], method, args)
  const ask = async (method, args) => JSON.parse(await call(method, args))
  const app = reactive({}) // filled below, with what the functions before it use
  const draft = useDraft('studio.app.version', () => app.own && !draft.published.number)

  function take(told) {
    app.root = told.root
    app.shipped = shippedLines(app.menu, told)
  }
  function arrange(bar) {
    const entries = entriesOf(bar)
    if (!same(entries, draft.content.entries)) {
      draft.change({ ...draft.content, entries })
    }
  }
  // An app went since the draft was kept, and what entries of it opened with it: they are left out.
  async function leaveOutGone(number) {
    const { content } = draft
    if (same(content, draft.published.content)) {
      return
    }
    const fitting = JSON.parse(await api.call('studio.app.version', [], 'fitting', [number, JSON.stringify(content)]))
    const gone = content.entries.length - fitting.entries.length
    if (gone && draft.content === content) {
      notify(t('{0} of the entries were left out: what they opened, or the role they were for, is not there any more.', gone), 'warning')
      draft.amend(fitting)
    }
  }
  // What everybody has of the app is another thing now: the menus, and what is said of it in the list of apps made here.
  async function renew() {
    await start()
    app.owns = await ask('own_apps')
    if (app.address) {
      take(await ask('menu_of_app', [draft.thing]))
    }
  }
  async function showOrHide(method, number) {
    await call(method, [number])
    await renew()
  }
  const whoSees = () => (app.own ? t('It appears on the home screen of everybody who may see something in it. Nobody gets a right they do not have.') : t('Everybody who may see what an entry opens finds it in the menu. Nobody gets a right they do not have.'))

  Object.assign(app, {
    draft,
    address: '',
    Canvas: markRaw(MenuCanvas),
    Picker: markRaw(AppPicker),
    tabs: [],
    tab: 'edit',
    devices: false,
    looking: false,
    own: false, // it was made here
    root: 0, // the number of its top menu, 0 until it is published
    shipped: [], // the entries it has from its app
    picked: '', // the key of the entry that is picked
    adding: null, // where the entry goes that is asked for now (EntryWork.vue)
    owns: [], // the apps made here: [{ id, name, picture, root, state: 'draft', 'shown' or 'taken_down' }]
    state: computed(() => app.owns.find((one) => one.id === draft.thing)?.state || ''), // of the one that is open, where it was made here
    roles: [], // [{ key, name }]
    offers: [], // the screens an entry can open: what a button can (screens/buttons.js), with `rules`
    menu: computed(() => state.menus.find((one) => one.id === app.root) || null),
    about: computed(() => (app.own && draft.content?.about) || null),
    name: computed(() => (app.about ? app.about.name : app.menu?.name || '')),
    icon: computed(() => (app.about ? pictureOf(app.about.picture) : app.menu?.icon || '')),
    title: computed(() => (app.address ? app.name.trim() || t('App without a name') : '')),
    subtitle: computed(() => (app.address ? app.own ? t('Made here') : t('Menu') : '')),
    bar: computed(() => barOf(app.shipped, draft.content?.entries || [])),
    line: computed(() => lineAt(app.bar, app.picked)),

    // `address`: the number Studio has for the app.
    async open(address) {
      const number = Number(address)
      Object.assign(app, { address: '', picked: '', adding: null })
      const told = await ask('menu_of_app', [number])
      Object.assign(app, { own: told.own })
      await Promise.all([draft.open(number), app.learn()])
      take(told)
      await leaveOutGone(number)
      const about = told.own ? [{ key: 'about', label: t('The app'), component: markRaw(AppAbout) }] : []
      Object.assign(app, { tabs: [{ key: 'edit', label: t('Entry'), component: markRaw(EntryEdit) }, ...about], tab: 'edit', address })
    },
    // What there is to choose from: it may have changed since, with an app that came or a role.
    async learn() {
      const [owns, told, roles] = await Promise.all([ask('own_apps'), ask('screens_for_apps'), api.call('studio.screen', [], 'roles', []).then(JSON.parse)])
      const withRules = new Set(told.filter((one) => one.rules).map((one) => one.key || one.action))
      const isOwn = (menu) => owns.some((one) => one.root === menu.id)
      // A screen goes by the app it came with, not by one it was put into here.
      const menus = [...state.menus.filter((menu) => !isOwn(menu)), ...state.menus.filter(isOwn)]
      Object.assign(app, { owns, roles, offers: offersOf(menus, told.map((one) => ({ ...one, links: [] }))).map((one) => ({ ...one, rules: withRules.has(one.action) })) })
    },
    // The apps that came with an installation, by their top menus. A dashboard that stands by itself is none.
    shippedApps: () => state.menus.filter((menu) => !app.owns.some((one) => one.root === menu.id) && !isDashboard(menu)),
    // What the dashboards are called that stand in the app (Dashboard.cpp).
    dashboards: () => (app.menu?.children || []).filter(isDashboard).map((one) => one.name),
    begin: async (menu) => String(await call('begin_app', [menu.id])),
    make: async (about, offers) => {
      const lines = offers.map((offer) => lineFor(offer.label, { kind: 'screen', action: offer.action }))
      return String(await call('make_app', [JSON.stringify({ about, entries: entriesOf(lines) })]))
    },

    pick(key) {
      app.picked = key
      app.tab = key ? 'edit' : app.tab
    },
    askNew: (site = null) => (app.adding = { site }),
    add(label, opens, site = null) {
      if (draft.content.entries.length >= MOST) {
        notify(t('At most {0} entries can be added to an app.', MOST))
        return
      }
      const line = lineFor(label, opens)
      arrange(placed(app.bar, line, site || siteForNew(app.bar, app.picked, opens.kind)))
      app.pick(line.key)
    },
    move(key, site) {
      const line = lineAt(app.bar, key)
      if (line?.entry && site) {
        arrange(placed(app.bar, line, site))
      }
    },
    stepOf: (by) => (app.line?.entry ? stepSite(app.bar, app.picked, by) : null),
    // Changes something of the entry that is picked: { label }, { opens } or { roles }.
    say(more, key = '') {
      const { picked } = app
      const entries = draft.content.entries.map((entry) => (entry.name === picked ? { ...entry, ...more } : entry))
      draft.change({ ...draft.content, entries: entries.map(({ roles, ...entry }) => (roles?.length ? { ...entry, roles } : entry)) }, key && `${key} ${picked}`)
    },
    sayAbout: (more, key = '') => draft.change({ ...draft.content, about: { ...app.about, ...more } }, key),
    async takeOff() {
      const { line } = app
      if (!line.children.length || (await sure(t('Take "{0}" off? What stands under it goes with it.', app.called(line)), t('Take it off')))) {
        Object.assign(app, { picked: '' })
        arrange(without(app.bar, line.key))
      }
    },
    // Takes the app made here that is open out of the menu, and puts that one, or another, back there as it was published last.
    takeDown: () => showOrHide('take_app_down', draft.thing),
    putBack: (number = draft.thing) => showOrHide('put_app_back', number),
    // Takes an app made here away for good. The screens in it stay, and with them the records.
    async takeAway(typed) {
      await draft.keep()
      if (draft.waiting) {
        throw new Error(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
      }
      await call('take_app_away', [draft.thing, typed])
      Object.assign(app, { address: '', picked: '', root: 0, shipped: [] })
      await start()
      location.hash = '#/apps'
    },
    // What it is called for everybody: that is typed to take it away.
    nameKnown: () => (app.root ? draft.published.content.about.name : app.about.name),

    deed: (opens) => deedOf(opens, app.offers),
    called: (line) => calledSo(line.label),
    roleName: (key) => app.roles.find((role) => role.key === key)?.name || key,
    sentences: () => {
      const was = draft.published.content
      const isNew = app.own && !draft.published.number
      return sentences({ bar: barOf(app.shipped, isNew ? [] : was.entries), about: was.about }, { bar: app.bar, about: app.about }, { offers: app.offers, roleName: app.roleName, isNew })
    },
    whenSeen: () => (session.user?.multi_company && session.user.companies?.length > 1 ? `${whoSees()} ${t('This is for all your companies.')}` : whoSees()),
    async published() {
      await renew()
      if (!app.own) {
        return t('Published. The menu is changed for everybody now.')
      }
      if (app.state === 'taken_down') {
        return t('Published. It stays out of the menu until you put it back there.')
      }
      if (app.menu) {
        return t('Published. It is on the home screen now.')
      }
      return opensSomething(app.bar) ? t('Published. People who may see something in it find it on their home screen. It is not on yours.') : t('Published. It appears on the home screen once there is something in it.')
    },
    key(event) {
      if (event.key === 'Escape' && app.picked) {
        app.picked = ''
        return true
      }
      if (event.key === 'Delete' && app.line?.entry) {
        app.takeOff()
        return true
      }
      return false
    },
  })
  return app
}
