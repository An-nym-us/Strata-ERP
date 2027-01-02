// What the screens share: the menu, the language, what was already asked of
// the server, and the message bar.
import { markRaw, reactive } from 'vue'

import { api, OVERTAKEN, session } from '../server/api.js'
import { forgetActivityKinds } from '../chatter/chatter.js'
import { forgetFields } from './exchange.js'
import { leaveWithChanges, unsavedOnScreen } from '../forms/leaving.js'
import { screenChanges } from '../debug/debug-mode.js'
import { setFormats } from '../server/moments.js'
import { t } from './texts.js'
import { knowEverywhere, written } from '../views/pyexpr.js'
import { parseXml } from '../views/xml.js'

export const state = reactive({
  ready: false,
  languages: [], // besides the one the apps are written in
  menus: [],
  ownScreens: [], // those apps bring themselves, as far as they are there for the person (app/app-screens.js)
  message: null, // { kind: 'error' | 'ok' | 'warning', text, undo: null | what takes it back, also: null | { label, run } }
  question: null, // asked before something is done: { title, text, go, hard, reply } (sure()), or a warning: { title, text, one, reply }
  names: {}, // model -> { id: display name }
  tints: {}, // model -> { id: number of its colour }
  pictures: {}, // model -> { id: the file with its picture }
  currencies: {}, // 'res.currency' -> { id: how it writes an amount } (currencyOf)
  job: 0, // the background job looked at in a window of its own (JobWindow.vue)
  window: null, // the form over the screen that an action opened: { key, action, screens, how } (ActionWindow.vue)
  viewing: null, // the files being looked at over the screen: { files, at } (FileViewer.vue)
  pages: {}, // a form's address -> which page of each of its notebooks is open, to come back to
  around: { list: '', ids: [] }, // the records the last list showed, in its order: a form opened from it goes to the next one
  searches: {}, // model -> the searches kept for it that the person has, null where they may keep none (search/saved.js)
  drafts: {}, // what was typed in a record's chatter and not sent yet, by "model,id"
  inbox: false, // whether an app installed has messages and activities: the bar's bell and clock show then
  slide: 'same', // the way the next screen comes in: 'forward', 'back' or 'same' (motion.js)
  saved: false, // a record was saved a moment ago: the form shows its tick
  trial: null, // a screen's XML being tried by who changes it: { model, type, id, arch }, drawn in place of the one it has
  epoch: 0, // goes up when what the screens show may all have changed (other companies, a saved view): they are drawn anew
})

const actions = new Map()
const screens = new Map()
let messageTimer = null

// Shows the "Saved" tick for a moment. It is kept here, not in the form, because the form of
// a record just made is drawn anew under its own address.
let savedTimer = null
export function flashSaved() {
  if (state.message && state.message.kind === 'error') {
    state.message = null // what was wrong before is no longer
  }
  state.saved = true
  clearTimeout(savedTimer)
  savedTimer = setTimeout(() => (state.saved = false), 1600)
}

// A save or a delete on these can change who the person is to the server (the companies they
// work in): the session is read again after one, so the bar shows it at once.
const aboutSelf = new Set(['res.users', 'res.company'])

// Dark unless light was chosen. The browser remembers it only for the screen before anyone is logged in.
export function setTheme(theme) {
  session.theme = theme === 'light' ? 'light' : 'dark'
  localStorage.setItem('strata.theme', session.theme)
  document.documentElement.dataset.theme = session.theme
}

// The number of who is signed in, 0 for nobody: every condition of a view knows it as uid.
const signedIn = () => (session.user ? session.user.uid : 0)
knowEverywhere({ uid: signedIn })

// What the server says of the person, taken over: who they are, how they read dates and numbers, their colours.
function know(user) {
  session.user = user
  setFormats(user.settings)
  if (user.settings && user.settings.theme) {
    setTheme(user.settings.theme)
  }
}
export async function selfMayHaveChanged(model) {
  if (aboutSelf.has(model)) {
    know(await api.whoami())
  }
}

const UNTIL_SEEN = Infinity // it stays until it is clicked away

// `stays`: for how many seconds it shows, where that is not the usual time.
export function notify(text, kind = 'error', undo = null, also = null, stays = 0) {
  state.message = { kind, text, undo, also }
  clearTimeout(messageTimer)
  messageTimer = stays === UNTIL_SEEN ? null : setTimeout(() => (state.message = null), stays ? stays * 1000 : also ? 12000 : kind === 'error' ? 9000 : undo ? 7000 : 2500)
}

// Asks before something is done, in the app's own dialog: true when the person goes on. `go` is what
// the button says, `hard` is for what cannot be taken back. "Delete it? It is gone." asks the first
// sentence large, and says the rest under it.
export function sure(question, go, hard = false) {
  const [title, ...rest] = question.split(/(?<=\?)\s+/u)
  return new Promise((done) => {
    const reply = (said) => {
      state.question = null
      done(said)
    }
    state.question = { title, text: rest.join(' '), go, hard, reply }
  })
}

// Shows what an onchange method warned: in the app's dialog with one button, or in the message bar
// with its title. `warning` is the server's { title, message, type: 'dialog' (the default) | 'notification' }, or null.
export function showWarning(warning) {
  if (!warning) {
    return
  }
  if (warning.type === 'notification') {
    notify(`${warning.title}: ${warning.message}`, 'warning')
  } else {
    state.question = { title: warning.title, text: warning.message, one: true, reply: () => (state.question = null) }
  }
}

// Says what was just done, with a button that takes it back while the message shows. `also`: what
// else could be done about it, { label, run }; the message is then a warning.
export const offerUndo = (text, undo, also = null, stays = 0) => notify(text, also ? 'warning' : 'ok', undo, also, stays)

// Runs something that asks the server; a refusal shows in the message bar, but not where nobody waits for the answer any more.
// That it is not known whether something was done stays there.
export async function attempt(work) {
  try {
    return await work()
  } catch (problem) {
    if (problem.mayBeDone) {
      notify(t('No answer came, so it is not known whether this was done. Look whether it was before you do it again.'), 'error', null, null, UNTIL_SEEN)
    } else if (problem.code !== OVERTAKEN) {
      notify(problem.message || String(problem))
    }
    return undefined
  }
}
export function answer(what) {
  const run = state.message && (what === 'also' ? state.message.also.run : state.message.undo)
  state.message = null
  return run ? attempt(run) : undefined
}

// ---- views that change while screens are open ---------------------------------------------

const onScreen = new Set() // the keys of `screens` asked for since the person came to the screen they are on
export const startScreen = () => onScreen.clear() // called where the address becomes another's (main.js)

// The views kept by `key` (loadViews): { out, said }, `said` being the answer as it came, to tell whether another says the same.
function askViews(key) {
  onScreen.add(key)
  if (!screens.has(key)) {
    const [model, views, changed] = JSON.parse(key)
    const asked = api.model(model, 'get_views', changed ? { views } : { views, context: { without_own_changes: true } }).then((got) => {
      const said = got.may || {}
      const out = { model, description: got.description || model, fields: {}, ids: {}, may: { create: said.create === true, write: said.write === true, unlink: said.unlink === true }, documents: got.documents || [], actions: got.actions || [], printers: got.printers || [], guardsAccess: got.guards_access === true, transient: got.transient === true }
      for (const field of got.fields) {
        out.fields[field.name] = field
      }
      for (const [type, view] of Object.entries(got.views)) {
        out[type] = parseXml(view.arch)
        out.ids[type] = view.id
      }
      return { out, said: JSON.stringify(got) }
    })
    screens.set(key, asked)
    asked.catch(() => screens.delete(key))
  }
  return screens.get(key)
}

// What a view is drawn from while its XML is tried: `trial` in place of the view it has.
function onTrial(out) {
  const { trial } = state
  return trial && trial.model === out.model && out[trial.type] && (out.ids[trial.type] || 0) === trial.id ? { ...out, [trial.type]: trial.tree } : out
}

// A model's views, read into trees, its fields by name, and what the user may do
// with its records (`may`: create, write, unlink) as the server said it. What the
// server did not say is not offered: the screens show no button for it.
// `views` is what get_views takes: [[view id or false, 'list'], ...].
export const loadViews = (model, views) => askViews(JSON.stringify([model, views, screenChanges.on])).then((got) => onTrial(got.out))

// Draws the screens with this XML for one of their views, or, for null, as they are. Text that no tree can be made of is refused.
export function tryView(trial) {
  if (!trial && !state.trial) {
    return
  }
  state.trial = trial && markRaw({ ...trial, tree: parseXml(trial.arch) })
  state.epoch += 1
}

// A screen's XML was changed: every view is read again.
export function viewsChanged() {
  screens.clear()
  state.trial = null
  state.epoch += 1
}

// Whether the person is in the middle of something that drawing the screen anew would take from them.
function inTheMiddle() {
  const { activeElement: at } = document
  const types = Boolean(at && at.matches && at.matches('input, textarea, select, [contenteditable]') && !at.closest('.view-editor'))
  return types || unsavedOnScreen() || Boolean(state.window || state.question || document.querySelector('.dialog-ground'))
}

// What the server says of the views kept by `key`; nothing where it refuses.
const saidOf = (key) => askViews(key).then(({ said }) => said, () => '')

// What live.js tells of when somebody changed a screen's XML, or the models have other fields: `mark` is what the server knows both
// by. What is on the screen is asked for again, and drawn anew where the answer is another; the other screens, and what was asked
// of the fields, are asked for when they are needed next.
export const viewNews = {
  mark: '',
  waiting: false,
  async changed() {
    const keys = [...onScreen]
    const before = await Promise.all(keys.map(saidOf))
    screens.clear()
    forgetFields()
    const now = await Promise.all(keys.map(saidOf))
    Object.assign(this, { waiting: this.waiting || now.join('\n') !== before.join('\n') })
  },
  // Once the person is done with what they do.
  settle() {
    if (this.waiting && !inTheMiddle()) {
      this.waiting = false
      state.epoch += 1
      notify(t('This screen was changed.'), 'ok')
    }
  },
}

// Everything asked of the server so far belonged to whoever was logged in then.
// review: what outlives a logout: what other modules keep, the tab's own storage, and answers that come in after it
function forget() {
  actions.clear()
  screens.clear()
  state.trial = null
  forgetFields()
  forgetActivityKinds()
  state.names = {}
  state.tints = {}
  state.pictures = {}
  state.currencies = {}
  state.pages = {}
  state.drafts = {}
  state.searches = {}
  state.around = { list: '', ids: [] }
  state.window = null
  state.menus = []
  state.ownScreens = []
  state.ready = false
}

// What there is to open: the menus, and the apps' own screens, each in the language chosen. False when they are of whoever was here before.
async function readMenus() {
  const asking = session.user && session.user.uid
  const [menus, own] = await Promise.all([api.menus(), api.screens()])
  if ((session.user && session.user.uid) !== asking) {
    return false
  }
  state.menus = menus
  state.ownScreens = own
  return true
}

export async function start() {
  const info = await api.info()
  viewNews.mark = info.screens || ''
  state.languages = info.languages || []
  state.inbox = info.inbox === true
  if (session.lang && !state.languages.includes(session.lang)) {
    session.lang = ''
  }
  if (await readMenus()) {
    Object.assign(state, { ready: true })
  }
}

// Someone is logged in: the server says who, and unless it wants a new password or two-factor login first, the menu is read.
async function entered() {
  forget()
  know(await api.whoami())
  session.changing = false
  if (!session.user.must_change_password && !session.user.must_set_up_two_factor) {
    await start()
  }
}

// The first thing the client does: ask who is logged in. No one is not a failure; the login screen shows.
export async function begin() {
  try {
    await entered()
  } catch (problem) {
    if (problem.status !== 401) {
      throw problem
    }
  } finally {
    session.asked = true
  }
}

export async function logIn(login, password, more) {
  await api.login(login, password, more)
  await entered()
}

export async function logInByPasskey(signed) {
  await api.passkeyLogin(signed)
  await entered()
}

// What the server wanted before anything else is done: on to the screens.
export const carryOn = () => attempt(entered)

export async function changePassword(old, fresh) {
  await api.changePassword(old, fresh)
  await entered()
}

// The person asked to choose a new password: before their screen is replaced, settle any edits
// open on it. Gives whether the screen may change.
export async function startPasswordChange() {
  if (!(await leaveWithChanges())) {
    return false
  }
  session.changing = true
  return true
}

// Works in other companies from now on: the server keeps the choice, and every screen is
// drawn anew, since which records there are depends on it. First asks about open edits.
export async function workIn(companies) {
  if (!(await leaveWithChanges())) {
    return false
  }
  know(await api.companies(companies))
  state.names = {}
  state.epoch += 1
  return true
}

export async function logOut() {
  if (!(await leaveWithChanges())) {
    return false
  }
  await api.logout()
  session.user = null
  forget()
  return true
}

// The person chooses their colours: shown at once, and kept by the server as their own setting,
// so it is theirs wherever they log in.
export async function chooseTheme(theme) {
  setTheme(theme)
  if (session.user) {
    await attempt(() => api.model('res.users.settings', 'call/set_values', { args: [{ theme: session.theme }] }))
  }
}

// Settings were saved: what the server says of the person, the menus and every view may all
// read differently now (a switch shows or hides fields), so all of it is asked for again.
export async function settingsChanged() {
  know(await api.whoami())
  actions.clear()
  state.searches = {}
  screens.clear()
  forgetFields()
  forgetActivityKinds()
  await readMenus()
}

// Apps came or went: the languages there are and whether there is an inbox may differ too.
export async function appsChanged() {
  await settingsChanged()
  await start()
}

export async function setLanguage(lang) {
  if (!(await leaveWithChanges())) {
    return false
  }
  session.lang = lang
  localStorage.setItem('strata.lang', lang)
  actions.clear()
  screens.clear()
  forgetFields()
  forgetActivityKinds()
  state.names = {}
  await readMenus()
  return true
}

// `id`: an action's number, or a model's name for its records with no action of their own.
export function loadAction(id) {
  if (!actions.has(id)) {
    actions.set(id, typeof id === 'string' ? Promise.resolve({ id, name: id, res_model: id, view_mode: ['list'], views: [], search_view_id: null, domain: [], context: {}, help: '', limit: 80 }) : api.action(id))
    actions.get(id).catch(() => actions.delete(id))
  }
  return actions.get(id)
}

// The kinds of view this client draws for an action, besides the form each opens a record in.
export const DRAWN = ['list', 'kanban', 'calendar', 'gantt', 'graph', 'pivot', 'activity']

// An action with its conditions and context worked out for the person, and for the record it was
// opened for (`active`, 0 for none): what Odoo writes as uid, active_id and context in them.
export function bindAction(action, active) {
  const names = { uid: signedIn(), active_id: active || null, active_ids: active ? [active] : [], context: {} }
  const context = { ...(action.context || written(action.context_text, names, {})), ...(action.defaults || {}) }
  names.context = { ...context, active_id: active || null }
  const kinds = action.view_mode.filter((kind) => DRAWN.includes(kind))
  return { ...action, context, domain: action.domain || written(action.domain_text, names, []), names, kinds: kinds.length ? kinds : ['list'], active }
}

// The views an action's screens need: each kind it offers, its form, and the search panel.
export function loadActionViews(action) {
  const idOf = (type) => {
    const pair = action.views.find((view) => view[1] === type)
    return pair && pair[0] ? pair[0] : false
  }
  const offered = action.view_mode.filter((kind) => DRAWN.includes(kind))
  if (!offered.includes('list') && offered.length) {
    offered.push('list') // the records behind a bar of a chart are listed, also where the action has no list
  }
  return loadViews(action.res_model, [...(offered.length ? offered : ['list']).map((kind) => [idOf(kind), kind]), [idOf('form'), 'form'], [action.search_view_id || false, 'search']])
}

// ---- the names of records shown as tags: asked for together, kept ----------------------

const wanted = new Map()

async function fetchNames(model) {
  const ids = [...wanted.get(model)]
  wanted.delete(model)
  const { names } = state
  let pairs = []
  try {
    pairs = (await api.model(model, 'name_search', { name: '', domain: [['id', 'in', ids]], limit: 0 })).result
  } catch {
    // shown by id below
  }
  if (state.names !== names) {
    return // somebody else is logged in by now, or works in other companies: these are not theirs to read
  }
  const known = { ...(names[model] || {}) }
  for (const [id, name] of pairs) {
    known[id] = name
  }
  for (const id of ids) {
    if (!(id in known)) {
      known[id] = `#${id}`
    }
  }
  names[model] = known
}

export function nameOf(model, id) {
  const known = state.names[model]
  if (known && id in known) {
    return known[id]
  }
  if (!wanted.has(model)) {
    wanted.set(model, new Set())
    setTimeout(() => fetchNames(model), 0)
  }
  wanted.get(model).add(id)
  return '...'
}

// What is wanted of many records, asked for together and kept in `state[place]`: 0 until the answer comes
// and for records that have none. `valueOf` takes it out of a record read with `fieldsOf(model)`; `also`: more to ask with.
function gatheredValues(place, fieldsOf, valueOf, also = {}) {
  const asked = new Map()
  async function fetchValues(model) {
    const ids = [...asked.get(model)]
    asked.delete(model)
    const values = state[place]
    const known = Object.fromEntries(ids.map((id) => [id, 0]))
    const fields = fieldsOf(model)
    try {
      // asked once: pictures and the signs of currencies are kept for as long as the page
      for (const record of (await api.model(model, 'search', { domain: [['id', 'in', ids]], fields, ...also }, true)).records) {
        known[record.id] = valueOf(...fields.map((name) => record[name])) || 0
      }
    } catch {
      // records without one are drawn plain
    }
    if (state[place] === values) { // nobody else has logged in meanwhile
      values[model] = { ...values[model], ...known }
    }
  }
  return (model, id) => {
    const known = state[place][model]
    if (known && id in known) {
      return known[id]
    }
    if (!asked.has(model)) {
      asked.set(model, new Set())
      setTimeout(() => fetchValues(model), 0)
    }
    asked.get(model).add(id)
    return 0
  }
}

// The number of the colour a record has (its `color` field), for tags. `colored` is said of the field
// that links to them (fields_get): the records of other models have no colour to ask for.
const colourOf = gatheredValues('tints', () => ['color'], (colour) => colour)
export const tintOf = ({ model, colored }, id) => (colored ? colourOf(model, id) : 0)

// How a currency writes an amount, by its number: { sign, after: whether the sign stands after it, digits }; null while that is
// not known, and for whoever may not read currencies. One no longer in use still says how old amounts are written.
const writingOf = gatheredValues('currencies', () => ['symbol', 'position', 'decimal_places'], (sign, position, digits) => sign && { sign, after: position !== 'before', digits: Number.isInteger(digits) ? digits : 2 }, { active_test: false })
export const currencyOf = (id) => (id && writingOf('res.currency', id)) || null
// One was saved: its sign may be another now.
export function forgetCurrencies(model) {
  if (model === 'res.currency') {
    state.currencies = {}
  }
}

// The file with a record's picture: a person's face, a company's logo.
export const pictureOf = gatheredValues('pictures', (model) => [model === 'res.company' ? 'logo' : 'image_1920'], (file) => file && file.id)
// A record was saved: its picture may be another now, or its contact's.
export function forgetPictures(model) {
  if (['res.partner', 'res.users', 'res.company'].includes(model)) {
    state.pictures = {}
  }
}

export function rememberName(model, id, name) {
  state.names[model] = { ...(state.names[model] || {}), [id]: name }
}

// ---- the menu ---------------------------------------------------------------------------

// The first entry at or below this one that opens something.
export function firstAction(menu) {
  if (menu.action && menu.action.model === 'ir.actions.act_window') {
    return menu
  }
  for (const child of menu.children || []) {
    const found = firstAction(child)
    if (found) {
      return found
    }
  }
  return null
}

// What an app that lists no records opens: the first entry at or below this one that goes to an address, shows a screen of the
// client or runs something. Null when there is none.
export function firstDeed(menu) {
  return menu.action || (menu.children || []).map(firstDeed).find(Boolean) || null
}

// Where a model's records are found from the menu: { action, root } of the first entry that lists them, or null.
export function firstMenuOf(menus, model, root = null) {
  for (const menu of menus) {
    const under = root || menu.id
    const found = menu.action && menu.action.res_model === model ? { action: menu.action.id, root: under } : firstMenuOf(menu.children || [], model, under)
    if (found) {
      return found
    }
  }
  return null
}

export function menuRoute(menu, rootId) {
  const target = firstAction(menu)
  return target ? { name: 'action', params: { action: target.action.id }, query: { m: rootId } } : null
}
