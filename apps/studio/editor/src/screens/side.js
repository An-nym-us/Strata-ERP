// Studio's own side: the screens of the ERP. A screen is reached through its menu, as people know it.
import { computed, markRaw, reactive, watch } from 'vue'

import { api } from '@client/server/api.js'
import { attempt, bindAction, loadAction, loadActionViews, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { parseXml, walk } from '@client/views/xml.js'
import { useDraft } from '../kit/draft.js'
import { areGone } from '../kit/roles.js'
import { same } from '../kit/written.js'
import AddToScreen from './AddToScreen.vue'
import FigureEdit from './FigureEdit.vue'
import ScreenCanvas from './ScreenCanvas.vue'
import ScreenEdit from './ScreenEdit.vue'
import ScreenPicker from './ScreenPicker.vue'
import { added, putBack, sentences, without } from './changes.js'
import { FIGURES, besides, figureSentences, isDrawn, stateOf } from './figures.js'
import { asHomes, asWritten, drawnFrom, whereabouts } from './homes.js'
import { mayHold, nodeAt, parentsOf, placeOf, samePlace, searchList, withoutMade } from './places.js'

// A new element as if it stood on the screen already.
const asNode = (element) => ({ ...element, attrs: { name: element.name, ...(element.group_by ? { context: `{'group_by': '${element.group_by}'}` } : {}) }, children: [] })
const homeOfNew = (changes, element) => changes.findLast((one) => one.do === 'add' && one.new.name === element.name).what

// Where a new element goes by itself: [where, at]; `at` is null where the screen has no place for it.
function placeFor(screen, element) {
  const node = asNode(element)
  if (screen.kind === 'search') {
    // After the last of its own list.
    const last = walk(screen.arch, ['field']).findLast((one) => ['field', 'filter'].includes(one.tag) && searchList(one) === searchList(node))
    return last ? ['after', screen.homeOf(last)] : ['inside', screen.homeOf(screen.arch)]
  }
  const picked = screen.pickedNode()
  const holder = picked && parentsOf(screen.arch).get(picked)
  if (holder && mayHold(holder, node)) {
    return ['after', screen.picked]
  }
  return ['inside', screen.homeOf([screen.arch, ...walk(screen.arch, ['field'])].find((one) => mayHold(one, node) && placeOf(screen.arch, one)))]
}

// The newest record there is, or the values a new one starts with.
async function sampleOf(model, fields) {
  const names = Object.keys(fields).filter((name) => fields[name].type !== 'binary')
  const [newest] = (await api.model(model, 'search', { domain: [], fields: names, limit: 1, order: 'id desc' }, true)).records
  const values = newest || (await api.model(model, 'default_get', {}, true)).values
  return { id: newest ? newest.id : 0, values: values || {} }
}

export function side() {
  const KINDS = { field: t('Field'), group: t('Group'), page: t('Tab'), button: t('Button'), notebook: t('Tabs'), separator: t('Heading'), sheet: t('Sheet'), header: t('Top bar'), form: t('Whole form'), list: t('Whole list'), kanban: t('Whole board'), card: t('Card'), footer: t('Bottom of the card'), search: t('Search'), filter: t('Filter') }
  const LABELS = { form: t('Form'), list: t('List'), kanban: t('Board'), graph: t('Chart'), pivot: t('Pivot table'), calendar: t('Calendar'), gantt: t('Timeline'), search: t('Search') }
  const NEW = { group: { string: t('New group') }, page: { string: t('New tab') }, separator: { string: t('New heading') } }
  const draft = useDraft('studio.screen')
  const looks = new Map() // changes -> the screen with them, for each state of it
  const call = (method, args) => api.call('studio.screen', [], method, args)
  const lookOf = (changes) => {
    const key = `${draft.thing}|${draft.state}|${JSON.stringify(changes)}`
    if (!looks.has(key)) {
      looks.set(
        key,
        call('look', [draft.thing, JSON.stringify(changes)]).then((arch) => markRaw(withoutMade(parseXml(arch)))),
      )
      looks.get(key).catch(() => looks.delete(key))
    }
    return looks.get(key)
  }

  // An app went, or was changed, and took a place with it that a change was about: that change is left out. What it kept to
  // roles stays so, by changes the server puts in its place.
  async function leaveOutLost(changes) {
    const fitting = JSON.parse(await call('fitting', [draft.thing, JSON.stringify(changes)]))
    const look = await lookOf(fitting)
    if (draft.content === changes && !same(fitting, changes)) {
      const isRolesOf = (other, one) => one.do === 'roles' && other.do === 'roles' && samePlace(other.what, one.what)
      const lost = changes.filter((one) => !fitting.some((other) => same(other, one) || isRolesOf(other, one)))
      if (lost.length) {
        notify(t('{0} of the changes have no place on this screen any more and were left out.', lost.length), 'warning')
      }
      draft.amend(fitting)
    }
    return look
  }

  // The newest wish that was asked for and is not taken over yet: { wanted: the changes with it, as homes, changes: the same as
  // written, key, before: the one it went on from, isDrawn, isRefused }. What is done next goes on from it.
  let asked = null
  const takeOver = ({ changes, key }) => {
    asked = null
    draft.change(changes, key)
  }
  // A wish that cannot be done is said and goes alone: those it went on from stay.
  const refuse = (mine, problem) => {
    mine.isRefused = true
    if (asked !== mine) {
      return
    }
    notify(problem.message)
    while (asked && asked.isRefused) {
      asked = asked.before
    }
    if (asked && asked.isDrawn) {
      takeOver(asked)
    }
  }
  // The server drew the screen with a wish: it is taken over unless more was asked for meanwhile, which holds it too.
  const accept = (mine) => {
    mine.isDrawn = true
    if (asked === mine) {
      takeOver(mine)
    }
  }
  let answered = Promise.resolve()

  const screen = reactive({
    draft,
    title: '',
    subtitle: '',
    address: '',
    Canvas: markRaw(ScreenCanvas),
    Picker: markRaw(ScreenPicker),
    tabs: [],
    tab: 'edit',
    devices: false,
    looking: false,
    names: KINDS, // what each kind of element is called
    kind: 'form',
    kinds: [], // the screens this menu has: [{ key: its address, label }]
    action: null,
    views: null, // what the client knows of them (loadViews)
    model: '',
    fields: {},
    record: null, // a record of the model, for the form to show something: { id, values }
    arch: null, // the screen with the draft's changes
    shipped: null, // the screen as the apps ship it
    state: '', // the draft's, when that was read
    now: null, // where everything is on it (whereabouts)
    picked: null, // the home of the element that is picked (homes.js)
    roles: [], // [{ key, name }]
    version: 0, // goes up when the screen is drawn anew

    // `address`: the number of an action, and which of its screens where that is not the form: "47", "47.list".
    async open(address) {
      const [number, kind = 'form'] = address.split('.')
      const action = bindAction(await loadAction(Number(number)), 0)
      const views = await loadActionViews(action)
      asked = null
      Object.assign(screen, { address: '', title: '', subtitle: '', arch: null, picked: null, record: null })
      const kinds = Object.keys(LABELS).filter((one) => (['form', 'search'].includes(one) || action.kinds.includes(one)) && views.ids[one])
      if (!kinds.includes(kind)) {
        throw new Error(t('This screen has no arrangement of its own yet, so there is nothing to change.'))
      }
      const [record, roles] = await Promise.all([
        kind === 'form' ? sampleOf(action.res_model, views.fields) : { id: 0, values: {} },
        screen.roles.length ? screen.roles : call('roles', []).then(JSON.parse),
        draft.open(views.ids[kind]),
      ])
      const shipped = await lookOf([])
      const arch = await lookOf(draft.content).catch(() => leaveOutLost(draft.content))
      const whole = FIGURES[kind] ? [{ key: isDrawn(kind) ? 'edit' : 'whole', label: LABELS[kind], component: markRaw(FigureEdit) }] : []
      const parts = isDrawn(kind) ? [] : [{ key: 'add', label: t('Add'), component: markRaw(AddToScreen) }, { key: 'edit', label: t('Edit'), component: markRaw(ScreenEdit) }]
      Object.assign(screen, { tabs: [...parts, ...whole], tab: 'edit' })
      Object.assign(screen, { kind, kinds: kinds.map((one) => ({ key: one === 'form' ? number : `${number}.${one}`, label: LABELS[one] })), action, views, model: action.res_model, fields: views.fields, record, roles })
      Object.assign(screen, { title: action.name, subtitle: LABELS[kind], shipped, state: draft.state, arch, now: markRaw(whereabouts(shipped, draft.content)), version: screen.version + 1 })
      screen.address = address
      if (draft.unsure) {
        notify(draft.unsure, 'warning')
      }
    },
    // The draft's changes, as homes.
    homes: computed(() => (screen.shipped && draft.content ? asHomes(screen.shipped, draft.content) : [])),
    asNode,
    // `wish`: from the changes there are (as homes) to those wanted. They are taken over once the server has drawn the screen
    // with them. What cannot be done is said, and nothing of it changes.
    change(wish, key = '') {
      const wanted = wish(asked ? asked.wanted : screen.homes)
      const mine = { wanted, changes: asWritten(screen.shipped, wanted), key, before: asked, isDrawn: false, isRefused: false }
      asked = mine
      answered = Promise.all([answered, lookOf(mine.changes).then(() => accept(mine), (problem) => refuse(mine, problem))])
    },
    settled: () => answered,
    // The screen these changes (as homes) make, without asking the server: good for reading what it is drawn from.
    archOf: (changes) => drawnFrom(screen.shipped, changes),
    homeOf: (node) => (node ? screen.now.homeOf(placeOf(screen.arch, node)) : null),
    nodeOf: (home) => (screen.arch && home ? nodeAt(screen.arch, screen.now.placeOf(home)) : null),
    pick(node) {
      screen.picked = screen.homeOf(node)
      screen.tab = node ? 'edit' : screen.tab
    },
    // Puts a new element ({ tag, name }) in; without a place after what is picked, else at the end of the first thing it may be
    // in. `more`: attributes it starts with. A tab brings the tabs it is one of where there are none.
    add(element, where = '', at = null, more = NEW[element.tag]) {
      const book = { tag: 'notebook', name: `${element.name}_tabs` }
      const [first, target] = at ? [where, at] : placeFor(screen, element)
      const isAlone = !target && element.tag === 'page'
      const [place, holder] = isAlone ? placeFor(screen, book) : [first, target]
      if (!holder) {
        notify(t('There is no place for it on this screen.'))
        return
      }
      screen.change((changes) => {
        const base = isAlone ? added(changes, book, place, holder) : changes
        const list = isAlone ? added(base, element, 'inside', homeOfNew(base, book), more) : added(base, element, place, holder, more)
        screen.picked = homeOfNew(list, element)
        return list
      })
      screen.tab = 'edit'
    },
    takeOff() {
      const {picked} = screen
      screen.picked = null
      screen.change((changes) => (picked.added ? putBack(changes, picked) : without(changes, picked)))
    },
    pickedNode: () => screen.nodeOf(screen.picked),
    // What an element is called: as the apps ship it, or on the screen as it is now. One without a label of its own goes by
    // the first field in it.
    nameAt(home, node = home.added ? screen.nodeOf(home) : nodeAt(screen.shipped, home)) {
      const labelOf = (one) => one.attrs.string || (one.tag === 'field' && screen.fields[one.attrs.name]?.label) || (one.tag === 'filter' && one.attrs.name) || ''
      const own = node ? labelOf(node) : ''
      const inside = node && !own && home.tag !== 'field' ? walk(node, ['field']).find((one) => one.tag === 'field' && labelOf(one)) : null
      return own || (inside ? t('{0} with "{1}"', KINDS[home.tag], labelOf(inside)) : home.tag === 'field' ? home.name : KINDS[home.tag])
    },
    nameNow: (home) => screen.nameAt(home, screen.nodeOf(home)),
    areGone: (roles) => areGone(roles, screen.roles),
    roleName: (key) => screen.roles.find((role) => role.key === key)?.name || key,
    sentences() {
      const looked = draft.unsure ? [draft.unsure] : []
      const before = asHomes(screen.shipped, draft.published.content || [])
      const stateWith = (changes) => stateOf(screen.kind, screen.archOf(changes), screen.fields)
      const whole = FIGURES[screen.kind] ? figureSentences(screen.kind, stateWith(before), stateWith(screen.homes), screen.fields) : []
      return isDrawn(screen.kind) ? [...looked, ...whole] : [...looked, ...whole, ...sentences(besides(screen.kind, screen.homes), besides(screen.kind, before), screen.nameAt, screen.roleName)]
    },
    putBack(home = screen.picked) {
      screen.change((changes) => putBack(changes, home))
    },
    key(event) {
      if (event.key === 'Escape' && screen.picked) {
        screen.picked = null
        return true
      }
      return false
    },
  })

  // Undo, an older version, a draft thrown away: the screen follows whatever the draft says. Where an app changed the screen itself
  // meanwhile, it is read anew.
  watch(
    [() => draft.content, () => draft.state],
    async ([changes, state]) => {
      asked = null // what was asked for went on from what stood before
      if (!draft.ready || !screen.address) {
        return
      }
      if (state !== screen.state) {
        await attempt(() => screen.open(screen.address))
        return
      }
      const arch = await attempt(() => lookOf(changes).catch(() => leaveOutLost(changes)))
      if (arch && draft.content === changes && screen.arch !== arch) {
        Object.assign(screen, { arch, now: markRaw(whereabouts(screen.shipped, changes)), version: screen.version + 1 })
      }
    },
  )
  return screen
}
