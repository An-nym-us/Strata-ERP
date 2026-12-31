// Studio's side for dashboards: numbers, charts and lists on one page, dragged to their places. What is seen on the canvas is what the
// person who works on it may see; everybody else sees their own numbers, or no tile where they may not ask for them.
import { computed, markRaw, reactive } from 'vue'

import { api, session } from '@client/server/api.js'
import { dated } from '@client/shared/domain.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { attempt, loadAction, notify, start, state, sure } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { useDraft } from '../kit/draft.js'
import { fitted, placed } from '../kit/grid.js'
import { areGone } from '../kit/roles.js'
import { same } from '../kit/written.js'
import AddTile from './AddTile.vue'
import DashboardCanvas from './DashboardCanvas.vue'
import DashboardPicker from './DashboardPicker.vue'
import DashboardSettings from './DashboardSettings.vue'
import EditTile from './EditTile.vue'
import { MOST_TILES, calledSo, cleaned, countableIn, fitting, grown, newId, newTile, rulesOf, tellingFields } from './choices.js'
import { choicesOf, completed, isCounted } from './chosen.js'
import { MOST_FILTERS, following, followingAll, isFollowing, settled, withFilter, withoutFilter } from './filters.js'
import { firstRoom, withoutTile } from './places.js'
import { askedBy } from './reading.js'
import { standingIn } from './standing.js'
import { rulesAtStart } from './starting.js'
import { firstSum, isNumber, restingOn } from './sums.js'
import { sentences } from './words.js'

const EMPTY = { name: '', place: '', roles: [], items: [] }

export function side() {
  const call = (method, args = []) => api.call('studio.dashboard', [], method, args)
  const ask = async (method) => JSON.parse(await call(method))
  const draft = useDraft('studio.dashboard.version', () => !draft.published.number)

  const board = reactive({}) // filled below, with what the function before it uses

  function requireKept() {
    if (draft.waiting) {
      throw new Error(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
    }
  }
  // The menus are others now, and the list says something else of it.
  async function renew() {
    await start()
    await board.learn()
  }

  Object.assign(board, {
    draft,
    address: '',
    Canvas: markRaw(DashboardCanvas),
    Picker: markRaw(DashboardPicker),
    tabs: [
      { key: 'add', label: t('Add'), component: markRaw(AddTile) },
      { key: 'edit', label: t('Tile'), component: markRaw(EditTile) },
      { key: 'settings', label: t('Dashboard'), component: markRaw(DashboardSettings) },
    ],
    tab: 'add',
    devices: true,
    looking: false,
    picked: '', // the id of the tile that is picked
    asking: null, // the kind of a new tile and where it goes, while it is asked what it is about: { type, spot }
    question: computed(() => Boolean(board.asking)),
    lost: [], // the ids of the tiles that cannot be shown to the person who works on it
    all: [], // [{ id, name, state, tag, menu: the number of the one that opens it, 0 for none }]
    places: [], // the apps it can stand in, with their groups and what it can stand after: [{ place, name, groups: [{ at, name, after: [{ at, name }] }], after }]
    roles: [], // [{ key, name }]
    fromRight: false, // the page is read from the right, and so is its grid (DashboardCanvas.vue)
    dragTile: null, // what a tile is dragged with, as long as there is a canvas
    items: computed(() => draft.content?.items || []),
    filters: computed(() => draft.content?.filters || []), // what readers can choose
    tile: computed(() => board.items.find((one) => one.id === board.picked) || null),
    countable: computed(() => countableIn(state.menus)),
    record: computed(() => board.all.find((one) => String(one.id) === board.address) || null),
    title: computed(() => (board.address ? draft.content?.name.trim() || t('Dashboard without a name') : '')),
    subtitle: computed(() => (board.address ? board.record?.state === 'taken_down' ? t('Taken down') : t('Dashboard') : '')),

    async open(address) {
      Object.assign(board, { address: '', picked: '', asking: null, lost: [] })
      await Promise.all([draft.open(Number(address)), board.learn()])
      Object.assign(board, { address, tab: board.areGone(draft.content.roles) ? 'settings' : draft.content.items.length ? 'edit' : 'add' })
      await board.findLost()
    },
    // What there is to choose from: it may have changed since, with an app that came or a role.
    async learn() {
      const [all, places, roles] = await Promise.all([ask('own_dashboards'), ask('places_for_dashboards'), api.call('studio.screen', [], 'roles', []).then(JSON.parse)])
      Object.assign(board, { all, places, roles })
    },
    // Where that cannot be told it is said, and work goes on: the tile it goes wrong with has to be taken off here.
    findLost: () => attempt(async () => (board.lost = JSON.parse(await api.call('studio.dashboard.version', [], 'lost_in_dashboard', [draft.thing, JSON.stringify(draft.content)])))),
    // Makes another one out of one there is, as it stands here at this moment. Gives its number.
    async copyOf(dashboard, name) {
      if (String(dashboard) === board.address) {
        await draft.keep()
        requireKept()
      }
      return String(await call('copy_dashboard', [dashboard, name]))
    },
    make: async (name) => String(await call('make_dashboard', [JSON.stringify({ ...EMPTY, name })])),

    pick(id) {
      board.picked = id
      board.tab = id ? 'edit' : board.tab
    },
    // Asks what a new tile is about, where it is about something, and puts it there. `spot`: { col, row }, or null for the first
    // place that is large enough.
    async add(type, spot = null) {
      if (board.items.length >= MOST_TILES) {
        notify(t('At most {0} tiles stand on a dashboard.', MOST_TILES))
      } else if (type === 'words') {
        board.putNew(newTile(type), spot)
      } else if (type === 'sum') {
        if (board.items.some(isNumber)) { // else it is offered in grey
          board.putNew({ ...newTile(type), ...firstSum(board.items) }, spot)
        }
      } else {
        board.asking = { type, spot }
      }
    },
    // `about`: one of `countable`. The tile takes the rules of that screen over, so that it counts what is listed there, and the filters it
    // is opened with (starting.js). Which of these it cannot have the panel says.
    async addAbout(about) {
      const { asking } = board
      const fits = fitting(await fieldsOf(about.model))
      const action = about.action ? await loadAction(about.action) : { domain: [] }
      const isPart = !rulesOf(action) // of what the screen lists: its own rules are none for a tile
      const { rules } = await rulesAtStart(action)
      const telling = asking ? await tellingFields(asking.type, fits, (body) => api.model(about.model, 'read_group', { ...body, domain: dated(rules, fits.byName) }, true)) : []
      if (!asking || board.asking !== asking) {
        return // closed or answered while the answers were on their way
      }
      const { type, spot } = asking
      const tile = newTile(type, about, fits, telling)
      board.asking = null
      if (tile) {
        const filters = await completed(board.filters, board.items)
        board.putNew(followingAll(cleaned({ ...tile, rules }), filters, board.items, Object.values(fits.byName)), spot)
      } else {
        notify(t('There is nothing in "{0}" that could be shown so.', about.label))
      }
      if (tile && isPart) {
        notify(t('"{0}" lists only some of its records, by rules a tile cannot have. The tile is about more of them, until you choose "Only some of them...".', about.label), 'warning')
      }
    },
    putNew(tile, spot) {
      if (board.place(fitted({ ...tile, ...(spot || firstRoom(board.items, tile) || {}) }))) {
        board.pick(tile.id)
      } else {
        notify(t('There is no room for it here.'))
      }
    },
    // Puts a tile where `tile` says; the others make room. False where there is none.
    place(tile, from = null) {
      const items = placed(board.items, tile, from)
      if (items && !same(items, board.items)) {
        draft.change({ ...draft.content, items })
      }
      return Boolean(items)
    },
    // Changes something of the tile that is picked; an empty choice takes it off.
    say(more, key = '') {
      const { picked, tile: was } = board
      const next = settled(cleaned({ ...was, ...more }), board.filters)
      if (askedBy(next) !== askedBy(was)) {
        // It shows something else now, so it is tried again, and so is what is worked out of it.
        const tried = [next, ...restingOn(board.items, picked)].map((one) => one.id)
        board.lost = board.lost.filter((id) => !tried.includes(id))
      }
      const higher = grown(next, was)
      const items = (higher !== next && placed(board.items, higher, was)) || board.items.map((tile) => (tile.id === picked ? next : tile)) // it stays as high where there is no room
      draft.change({ ...draft.content, items }, key && `${key} ${picked}`)
    },
    sayAbout: (more, key = '') => draft.change({ ...draft.content, ...more }, key),

    // ---- what readers can choose ----

    // `about`: what it is for (offeredFor in filters.js), null for a time. The tiles that can follow it do.
    async addFilter(kind, about) {
      if (board.filters.length >= MOST_FILTERS) {
        notify(t('Readers can choose {0} things at most.', MOST_FILTERS))
        return
      }
      const { thing, content } = draft
      const filter = { id: newId('f'), kind, ...(kind === 'link' ? { model: about.key } : {}) }
      const known = { ...filter, choices: kind === 'choice' ? choicesOf(about.field) : [] }
      const items = await withFilter(content.items, known, about?.field.name)
      if (draft.thing !== thing || draft.content !== content) {
        return // something else was done while the fields were looked for
      }
      draft.change({ ...content, filters: [...board.filters, filter], items })
      const counted = items.filter(isCounted)
      notify(t('{0} of {1} tiles follow it. Click a tile to change that.', counted.filter((tile) => isFollowing(tile, filter.id)).length, counted.length))
    },
    sayOfFilter(id, more, key = '') {
      draft.change({ ...draft.content, filters: board.filters.map((filter) => (filter.id === id ? cleaned({ ...filter, ...more }) : filter)) }, key && `${key} ${id}`)
    },
    takeFilterOff(id) {
      const filters = board.filters.filter((filter) => filter.id !== id)
      const next = { ...draft.content, filters, items: withoutFilter(board.items, filters, id) }
      if (!filters.length) {
        delete next.filters // as one on which there never was any
      }
      draft.change(next)
    },
    // By which field the tile that is picked follows a filter; '' for not at all.
    follow(id, field) {
      const { tile: was } = board
      const next = settled(following(was, id, field), board.filters)
      draft.change({ ...draft.content, items: board.items.map((tile) => (tile === was ? next : tile)) })
    },
    // Takes the tile that is picked off, and with it what is worked out of it, once that was said yes to.
    async takeOff() {
      const { tile, items } = board
      const sums = restingOn(items, tile.id)
      if (sums.length) {
        const names = sums.map(calledSo)
        const [question, go] = names.length > 1 ? [t('These are worked out from it: {0}. Take all of them off?', names.map((name) => `“${name}”`).join(', ')), t('Take all off')] : [t('“{0}” is worked out from it. Take both off?', ...names), t('Take both off')]
        if (!(await sure(question, go)) || board.items !== items) {
          return // something else was done while it was asked
        }
      }
      const left = [tile, ...sums].reduce((rest, { id }) => withoutTile(rest, rest.find((one) => one.id === id)), items) // each from where it stands by then
      board.picked = ''
      draft.change({ ...draft.content, items: left })
      if (left.some((one) => !items.includes(one))) {
        const { content } = draft
        notify(t('Taken off. What stood under it moved up.'), 'ok', () => draft.content === content && draft.undo())
      }
    },

    // ---- showing and hiding all of it ----

    async takeDown() {
      await call('take_dashboard_down', [draft.thing])
      await renew()
    },
    async putBack() {
      await call('put_dashboard_back', [draft.thing])
      await renew()
    },
    // Deletes it for good; its name was typed.
    async takeAway(typed) {
      await draft.keep()
      requireKept()
      await call('take_dashboard_away', [draft.thing, typed])
      Object.assign(board, { address: '', picked: '' })
      await start()
      location.hash = '#/dashboards'
    },
    // What it is called for everybody: that is typed to delete it.
    nameKnown: () => (draft.published.number ? draft.published.content.name : draft.content.name),

    areGone: (roles) => areGone(roles, board.roles),
    nobody: t('The roles this dashboard was kept to are not there any more, so nobody finds it. Choose others, or take them off.'),
    roleName: (key) => board.roles.find((role) => role.key === key)?.name || key,
    placeName: (place) => board.places.find((one) => one.place === place)?.name || t('an app that is not there'),
    standing: (content) => standingIn(content, board.places, board.record?.menu),
    sentences: () => sentences(draft.published.number ? draft.published.content : EMPTY, draft.content, { placeName: board.placeName, standing: board.standing, roleName: board.roleName, isNew: !draft.published.number }),
    whenSeen() {
      if (board.areGone(draft.content.roles)) {
        return board.nobody
      }
      const who = t('Everybody it is for finds it in the menu. They see their own numbers: a tile about something they may not see is not there for them.')
      return session.user?.multi_company && session.user.companies?.length > 1 ? `${who} ${t('This is for all your companies.')}` : who
    },
    async published() {
      await renew()
      await board.findLost()
      const { content } = draft.published
      const isUnknown = content.under && !board.standing(content).isThere // a group for others, or one whose roles are gone
      return board.areGone(content.roles) ? `${t('Published.')} ${board.nobody}` : isUnknown ? t('Published.') : t('Published. It is in the menu now.')
    },
    key(event) {
      const onward = board.fromRight ? -1 : 1
      const step = { ArrowLeft: [-onward, 0], ArrowRight: [onward, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key]
      const { tile } = board
      if (!tile) {
        return false
      }
      if (event.key === 'Escape') {
        board.picked = ''
      } else if (event.key === 'Delete' || event.key === 'Backspace') {
        board.takeOff()
      } else if (step) {
        const [columns, rows] = step
        board.place(fitted(event.shiftKey ? { ...tile, span: tile.span + columns, rows: tile.rows + rows } : { ...tile, col: tile.col + columns, row: tile.row + rows }), tile)
      } else {
        return false
      }
      return true
    },
  })
  return board
}
