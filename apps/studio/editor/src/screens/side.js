// Studio's own side: the screens of the ERP. A screen is reached through its menu, as people know it.
import { computed, h, markRaw, reactive, watch } from 'vue'

import { debugMode } from '@client/debug/debug-mode.js'
import { api } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { attempt, bindAction, loadAction, loadActionViews, notify, state } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { parseXml, walk } from '@client/views/xml.js'
import { useDraft } from '../kit/draft.js'
import { sideBySide } from '../kit/pair.js'
import { areGone, roleCalled } from '../kit/roles.js'
import { same } from '../kit/written.js'
import AddToPaper from './AddToPaper.vue'
import AddToScreen from './AddToScreen.vue'
import CompanyPaper from './CompanyPaper.vue'
import FigureEdit from './FigureEdit.vue'
import PaperCanvas from './PaperCanvas.vue'
import PaperEdit from './PaperEdit.vue'
import ScreenCanvas from './ScreenCanvas.vue'
import ScreenEdit from './ScreenEdit.vue'
import ScreenPicker from './ScreenPicker.vue'
import ScreenSettings from './ScreenSettings.vue'
import ScreenXml from './ScreenXml.vue'
import WhoMay from './WhoMay.vue'
import { comesAfter, decidedLines } from './after.js'
import { asker } from './asking.js'
import { NO_LEAD, countedFor, deedOf, isWork, offerFor, offersOf } from './buttons.js'
import { hiddenBy, insteadOf, isAbout, isCount, madeAs, putBack, remade, saidOnScreens, sentences, withAttribute, withWhen, without } from './changes.js'
import { paperBeside } from './companypaper.js'
import { documentsOf } from './documents.js'
import { pictureFor } from './fields.js'
import { FIGURES, figureSentences, isDrawn, stateOf, staying } from './figures.js'
import { asHomes, asWritten, drawnFrom, whereabouts } from './homes.js'
import { needLines, needsToSay } from './needs.js'
import { rename } from './naming.js'
import { labelled } from './paperchanges.js'
import { isMade, isPaper, keyOf, nodeAt, parentsOf, pickable, placeOf, samePlace, withoutMade } from './places.js'
import { arranged, asNode, homeOfNew, putIn, siteFor } from './placing.js'
import { hideHere } from './pointing.js'
import { daysLost } from './searching.js'
import { seers } from './seen.js'
import { wishes } from './wishes.js'

const NOTHING = { tag: '', attrs: {}, children: [] } // no screen yet
const PICTURES = { field: 'text', group: 'group', page: 'tab', button: 'button', separator: 'words', filter: 'eye', card: 'form' }

const call = (method, args) => api.call('studio.screen', [], method, args)

// Draws the screen the server gives for a list of changes: without the smart buttons the engine makes by itself, but for those that can be
// arranged. Only where there are any is it asked which those are.
const drawer = (draft, learnLinked) => async (xml, changes) => {
  const arch = parseXml(xml)
  if (!walk(arch).some(isMade)) {
    return markRaw(arch)
  }
  const { linked, box } = await learnLinked()
  const named = [changes, draft.content, draft.published.content].flatMap((list) => (list || []).filter(isCount)).map((one) => one.new.name)
  const isBoxMade = !box && !changes.some((one) => one.do === 'add' && one.new.tag === 'box')
  return markRaw(withoutMade(arch, new Set([...linked.map((one) => one.name), ...named]), isBoxMade))
}

// Asks once and keeps the answer, until `forget()` or where nothing came of it.
function once(ask) {
  let answer = null
  const answerOf = () => {
    if (!answer) {
      const mine = ask()
      answer = mine
      mine.catch(() => {
        answer = answer === mine ? null : answer
      })
    }
    return answer
  }
  const forget = () => {
    answer = null
  }
  return Object.assign(answerOf, { forget })
}

// What a method says of a list of changes, read by `read(text, changes)`; each list is asked about once for each state of the screen, until
// `forget()`.
function askedOnce(draft, method, read) {
  const answers = new Map() // changes -> the answer
  const ask = (changes) => {
    const key = `${draft.thing}|${draft.state}|${JSON.stringify(changes)}`
    if (!answers.has(key)) {
      const answer = call(method, [draft.thing, JSON.stringify(changes)]).then((text) => read(text, changes))
      answers.set(key, answer)
      answer.catch(() => answers.get(key) === answer && answers.delete(key))
    }
    return answers.get(key)
  }
  return Object.assign(ask, { forget: () => answers.clear() })
}

// The newest record there is, or with `isForm` the values a new one starts with: nobody prints one that is not kept yet.
async function sampleOf(model, fields, isForm) {
  const names = Object.keys(fields).filter((name) => fields[name].type !== 'binary')
  const [newest] = (await api.model(model, 'search', { domain: [], fields: names, limit: 1, order: 'id desc' }, true)).records
  const values = newest || (isForm && (await api.model(model, 'default_get', {}, true)).values)
  return { id: newest ? newest.id : 0, values: values || {} }
}

const HAS_SETTINGS = ['form', 'list', 'kanban', 'calendar', 'gantt'] // what can be done there can be chosen (ScreenSettings.vue)
// What stands in the panel beside a screen of this kind; `label`: what the kind is called.
function tabsFor(kind, label) {
  const [add, edit] = kind === 'document' ? [AddToPaper, PaperEdit] : [AddToScreen, ScreenEdit]
  const parts = isDrawn(kind) ? [] : [{ key: 'add', label: t('Add'), component: markRaw(add) }, { key: 'edit', label: t('Edit'), component: markRaw(edit) }]
  const figure = FIGURES[kind] ? [FigureEdit] : []
  const last = HAS_SETTINGS.includes(kind) ? [ScreenSettings] : figure.length ? [WhoMay] : [] // the settings end with who may do what
  const all = [...figure, ...last]
  const whole = all.length ? [{ key: isDrawn(kind) ? 'edit' : 'whole', label, component: markRaw({ name: 'WholeScreen', render: () => all.map((one) => h(one)) }) }] : []
  const paper = kind === 'document' ? [{ key: 'paper', label: t('Paper'), component: markRaw(CompanyPaper) }] : []
  const xml = debugMode.on ? [{ key: 'xml', label: 'XML', component: markRaw(ScreenXml) }] : []
  return [...parts, ...paper, ...whole, ...xml]
}

// What is known of the fields on a screen, those of its lines among them: they are asked for once for each model.
function knownFields(screen) {
  const ofModels = reactive({}) // model -> name -> field
  const linesOf = (node) => [screen.arch, screen.shipped].map((arch) => arch && placeOf(arch, node)?.lines).find(Boolean)
  const ofLines = (lines) => ofModels[screen.fields[lines]?.model] || {}
  const know = (model, fields) => {
    ofModels[model] = Object.fromEntries(fields.map((field) => [field.name, field]))
  }
  const learnFields = async (model) => ofModels[model] || know(model, await fieldsOf(model))
  // The fields of every table of lines on a form.
  const learnLines = (arch) => Promise.all(arch.tag === 'form' ? walk(arch, ['field']).filter((node) => node.children.some((child) => child.tag === 'list') && screen.fields[node.attrs.name]?.model).map((node) => learnFields(screen.fields[node.attrs.name].model)) : [])
  // Those the element is among, or that a rule about it can ask: of the lines for a column.
  const fieldsFor = (node) => {
    const lines = linesOf(node)
    return lines ? ofLines(lines) : screen.fields
  }
  const fieldOf = (node) => (node?.tag === 'field' && fieldsFor(node)[node.attrs.name]) || null
  return { learnFields, learnLines, fieldsFor, fieldOf, ofLines }
}

// What the buttons of a screen can open and what they do in words: asked of the server once for each screen, when it is needed.
function buttonsOf(screen) {
  const told = async (method) => JSON.parse(await call(method, [screen.draft.thing]))
  const choicesNow = once(() => told('button_choices'))
  const learnOffers = once(async () => {
    const { thing } = screen.draft
    const [screens, more] = await Promise.all([told('screens_to_open'), choicesNow()])
    if (screen.draft.thing === thing) {
      Object.assign(screen, { offers: offersOf(state.menus, screens), printable: more.documents, texts: more.texts, letters: more.letters, linked: more.linked || [] })
    }
  })
  // The smart buttons the engine makes by itself that can be arranged here, and whether the box they are in is the screen's own. Where
  // that cannot be learnt there are none, and the screen is there all the same.
  async function learnLinked() {
    const { linked = [], box = true } = await choicesNow().catch(() => ({}))
    return { linked, box }
  }
  async function learnLabels(model) {
    if (!screen.labels[model]) {
      const fields = await fieldsOf(model)
      Object.assign(screen.labels, { [model]: Object.fromEntries(fields.map((field) => [field.name, field.label])) })
    }
  }
  // Whatever it takes to say what the buttons among these changes do.
  async function learnWork(changes) {
    const works = changes.filter(isWork).map((one) => one.new)
    if (works.length) {
      await learnOffers()
      const models = works.filter((work) => work.does === 'linked').map((work) => offerFor(work, screen.offers)?.model)
      await Promise.all(models.filter(Boolean).map(learnLabels))
    }
  }
  const forget = () => {
    choicesNow.forget()
    learnOffers.forget()
    Object.assign(screen, { offers: [], printable: [], texts: [], letters: '', linked: [] })
  }
  return { learnOffers, learnLinked, learnLabels, learnWork, forget }
}

export function side() {
  const KINDS = { field: t('Field'), group: t('Group'), page: t('Tab'), button: t('Button'), notebook: t('Tabs'), separator: t('Heading'), sheet: t('Sheet'), header: t('Top bar'), form: t('Whole form'), list: t('Whole list'), kanban: t('Whole board'), card: t('Card'), footer: t('Bottom of the card'), search: t('Search'), filter: t('Filter'), box: t('Smart buttons'), chatter: t('Messages and activities') }
  const LABELS = { form: t('Form'), list: t('List'), kanban: t('Board'), graph: t('Chart'), pivot: t('Pivot table'), calendar: t('Calendar'), gantt: t('Timeline'), search: t('Search') }
  const IN_SEARCH = { names: { ...KINDS, separator: t('Line between filters') }, pictures: { ...PICTURES, separator: 'line' } } // where a heading is none
  const NEW = { group: { string: t('New group') }, page: { string: t('New tab') }, separator: { string: t('New heading') } }
  const screen = reactive({}) // filled below: its parts are made for it first
  const documents = documentsOf(screen, call)
  const draft = useDraft('studio.screen', () => documents.isNew)
  const papers = paperBeside(screen, useDraft('studio.paper'))
  const drafts = sideBySide(draft, papers.draft, {
    main: () => t('This document'),
    beside: () => t('Paper of {0}', papers.company.name),
    refused: (why) => t('The paper was not published: {0}', why),
    half: (why) => t('The paper is published, the document is not. {0}', why),
  })
  const buttons = buttonsOf(screen)
  const known = knownFields(screen)
  const fieldsAt = (home) => (home.lines ? known.ofLines(home.lines) : screen.fields)
  const drawnOf = drawer(draft, buttons.learnLinked)
  const lookOf = askedOnce(draft, 'look', drawnOf)
  const neededBy = askedOnce(draft, 'needed_by', (text) => JSON.parse(text))
  const viewsAfter = askedOnce(draft, 'after', async (text, changes) => {
    const { roles, views } = JSON.parse(text)
    return { roles, views: await Promise.all(views.map(async (one) => ({ ...one, arch: await drawnOf(one.arch, changes) }))) }
  })
  const { needsOf, askNeeds } = asker(screen, neededBy)
  const viewers = seers(screen)
  // Which windows start with a filter of this search; where that cannot be learnt nothing is said of it.
  const startsNow = () => call('filters_at_start', [draft.thing]).then(JSON.parse, () => [])

  // ---- what comes after Studio's changes ----

  let hasLater = true // something may come after them on this screen; which views do does not hang on the changes
  const sheetOf = (seen) => documents.sheetOf(seen, screen.shipped, screen.model, screen.fields, screen.record)
  // The views after these changes. Where nothing ever comes, or it cannot be told, the screen is shown as Studio leaves it.
  const viewsLater = (changes) => (hasLater ? viewsAfter(changes).catch(() => null) : { views: [] })
  // What they make of `arch`, the screen with these changes.
  async function laterOf(arch, changes) {
    const later = await viewsLater(changes)
    hasLater = !later || later.views.length > 0
    const after = comesAfter(arch, later ? later.views : [], later?.roles)
    return markRaw(isPaper(arch) ? { ...after, sheet: await sheetOf(after.seen) } : after)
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
  const asked = wishes((changes) => Promise.all([lookOf(changes), viewsLater(changes)]), draft.change)

  Object.assign(screen, {
    draft,
    drafts, // that one and the paper of the company, while a document is open (kit/pair.js)
    papers,
    documents,
    names: KINDS, // what each kind of element is called
    pictures: PICTURES,
    title: '',
    subtitle: '',
    address: '',
    Canvas: markRaw(ScreenCanvas),
    Picker: markRaw(ScreenPicker),
    tabs: [],
    tab: 'edit',
    devices: false,
    looking: false,
    kind: 'form',
    kinds: [], // the screens this menu has: [{ key: its address, label }]
    action: null,
    views: null, // what the client knows of them (loadViews)
    model: '',
    fields: {},
    record: null, // a record of the model, for the form to show something: { id, values }
    arch: null, // the screen with the draft's changes, as they leave it: what is picked and moved is an element of this
    later: markRaw(comesAfter(NOTHING, [])), // what comes after them, and the screen as people see it (after.js)
    showingLater: false, // it is pointed out what later views decide
    question: null, // asked now, before something that is needed goes (NeedsDialog.vue)
    asksRole: false, // the panel is to go to the role to find
    shipped: null, // the screen as the apps ship it
    state: '', // the draft's, when that was read
    now: null, // where everything is on it (whereabouts)
    keptTo: markRaw(new Map()), // the roles its elements ask for as the apps ship them, once they were learnt (seen.js)
    picked: null, // the home of the element that is picked (homes.js)
    typing: null, // the home of the one that is given another name where it stands
    roles: [], // [{ key, name }]
    offers: [], // what a button of this screen can open (buttons.js), once learnOffers was asked
    printable: [], // the documents one can print, from then on too: [{ key, name }]
    texts: [], // those a letter can begin with, in the same way
    letters: '', // why no letter can be written here: 'mail' or 'messages', '' for no such reason
    linked: [], // the smart buttons the engine makes by itself, each with the window it opens: [{ name, action }]
    starts: [], // the windows that start with a filter of this search: [{ filter: its name, window: what it is called }]
    labels: {}, // what the fields of other models are called: model -> name -> label (learnLabels)
    version: 0, // goes up when the screen is drawn anew
    onCanvas: null, // while it is drawn: { isDrawn(node), isFromRight() }, by pointing.js

    // `address`: the number of an action, and which of its screens where that is not the form: "47", "47.list", "47.paper.12" for
    // a printed document, by the number of its view. A menu without a form (tags, typed in their list) opens with its first screen.
    async open(address) {
      const [number, shown = '', view] = address.split('.')
      const isPaperOpen = papers.draft.ready
      drafts.layAside()
      papers.chosen = 0
      const action = bindAction(await loadAction(Number(number)), 0)
      const views = await loadActionViews(action)
      asked.forget()
      hasLater = true
      buttons.forget()
      neededBy.forget() // it hangs on other screens and apps too, which may have changed since
      screen.question?.reply('go')
      Object.assign(screen, { address: '', title: '', subtitle: '', arch: null, later: markRaw(comesAfter(NOTHING, [])), showingLater: false, picked: null, typing: null, record: null })
      const kinds = Object.keys(LABELS).filter((one) => (['form', 'search'].includes(one) || action.kinds.includes(one)) && views.ids[one])
      const usual = kinds[0] || 'form'
      const kind = shown === 'paper' ? 'document' : shown || usual
      await documents.learn(action.res_model, !views.transient)
      const { model, fields } = kind === 'document' ? await documents.recordsOf(Number(view), action.res_model, views.fields) : { model: action.res_model, fields: views.fields }
      if (kind !== 'document' && !kinds.includes(kind)) {
        throw new Error(t('This screen has no arrangement of its own yet, so there is nothing to change.'))
      }
      const [record, roles] = await Promise.all([
        ['form', 'document'].includes(kind) ? sampleOf(model, fields, kind === 'form') : { id: 0, values: {} },
        screen.roles.length ? screen.roles : call('roles', []).then(JSON.parse),
        draft.open(kind === 'document' ? Number(view) : views.ids[kind]),
      ])
      const shipped = await lookOf([])
      const arch = await lookOf(draft.content).catch(() => leaveOutLost(draft.content))
      documents.begin()
      Object.assign(screen, { names: KINDS, pictures: PICTURES, starts: [], ...(kind === 'search' ? { ...IN_SEARCH, starts: await startsNow() } : {}) })
      Object.assign(screen, { shipped, state: draft.state, model, fields, record, roles })
      const later = await laterOf(arch, draft.content)
      await attempt(() => Promise.all([buttons.learnWork([...draft.content, ...(draft.published.content || [])]), known.learnLines(shipped)]))
      Object.assign(screen, { tabs: tabsFor(kind, LABELS[kind]), tab: 'edit' })
      Object.assign(screen, { kind, Canvas: markRaw(kind === 'document' ? PaperCanvas : ScreenCanvas), kinds: kinds.map((one) => ({ key: one === (shown ? 'form' : usual) ? number : `${number}.${one}`, label: LABELS[one] })), action, views })
      Object.assign(screen, { title: action.name, subtitle: LABELS[kind] || arch.attrs.string, arch, later, now: markRaw(whereabouts(shipped, draft.content)), version: screen.version + 1 })
      screen.address = address
      if (kind !== 'document') {
        viewers.learn()
      } else if (isPaperOpen) {
        await attempt(papers.open) // what was done to it is seen on this document too
      }
      if (draft.unsure) {
        notify(draft.unsure, 'warning')
      }
    },
    // The draft's changes, as homes.
    homes: computed(() => (screen.shipped && draft.content ? asHomes(screen.shipped, draft.content) : [])),
    asNode,
    // `wish`: from the changes there are (as homes) to those wanted. They are taken over once the server has drawn the screen
    // with them. What cannot be done is said, and nothing of it changes: the promise it gives is false then.
    change(wish, key = '') {
      const wanted = arranged(screen, wish(screen.wanted()))
      return asked.add(wanted, asWritten(screen.shipped, wanted), key)
    },
    settled: asked.settled,
    pending: computed(() => Boolean(asked.wanted())),
    // The changes as they are wanted now, whether they are drawn yet or not.
    wanted: () => asked.wanted() || screen.homes,
    // The same as `change`, for what takes something away from people: `doing` (ASKED). It shows at once, and when somebody
    // needs it a question comes over it.
    takeAway(next, doing, home = screen.picked) {
      const before = screen.wanted()
      const done = screen.change(next)
      return askNeeds([before, screen.wanted()], home, doing, done)
    },
    // The same for what was changed letter by letter since it was as `before` says.
    renamed: (before, home) => askNeeds([before, screen.wanted()], home, 'rename', asked.settled()),
    // What keeps this from being published, and what else it takes from somebody, for "Review and publish": as it is now, not as
    // it was when a change was made.
    async needs() {
      if (screen.kind === 'document') {
        return [] // nothing hangs on what is printed, and calling a thing otherwise there is what paper is for
      }
      neededBy.forget()
      const published = draft.published.content || []
      const [now, before] = await Promise.all([needsOf(draft.content), needsOf(published).catch(() => [])])
      return needLines(needsToSay(now, before), screen)
    },
    writtenAs: async (changes) => JSON.parse(await call('written', [draft.thing, JSON.stringify(changes)])),
    // What each role may do with the records of the screen (WhoMay.vue).
    whoMay: async () => JSON.parse(await call('who_may', [draft.thing])),
    // What comes later decides of an element of the screen, by its home: Map of thing -> app.
    decidedAt: (home) => screen.later.decided.get(screen.nodeOf(home)) || new Map(),
    decidedLines: (home) => decidedLines(screen.decidedAt(home)),
    // What the arrangement says of who sees an element, as sentences, and whether the app keeps it to some roles.
    whoSees: viewers.lines,
    isForFew: viewers.isKept,
    // The screen these changes (as homes) make, without asking the server: good for reading what it is drawn from.
    archOf: (changes) => drawnFrom(screen.shipped, changes),
    homeOf: (node) => (node ? screen.now.homeOf(placeOf(screen.arch, node)) : null),
    nodeOf: (home) => (screen.arch && home ? nodeAt(screen.arch, screen.now.placeOf(home)) : null),
    // A table of lines is picked as the field that holds them.
    pick(node) {
      screen.typing = null
      screen.picked = screen.homeOf((node?.tag === 'list' && parentsOf(screen.arch).get(node)) || node)
      screen.tab = node ? 'edit' : screen.tab
    },
    // Puts a new element ({ tag, name }) in; without a place after what is picked, else at the end of the first thing it may be
    // in. `more`: attributes it starts with.
    add(element, where = '', at = null, more = isPaper(screen.arch) || screen.kind === 'search' ? {} : NEW[element.tag]) {
      const made = { ...element }
      delete made.into // the list a new column is for: that is said by where it is put
      delete made.labels // what fields of linked records are called on paper: each is a change of its own
      const site = at ? { where, at } : siteFor(screen, element, more)
      if (!site.at) {
        notify(t('There is no place for it on this screen.'))
        return
      }
      screen.change((changes) => {
        const list = putIn(changes, made, site, more)
        screen.picked = homeOfNew(list, made)
        return labelled(list, screen.picked, element.labels)
      })
      screen.tab = 'edit'
    },
    // Puts the steps a record goes through, a choice or a link, into the bar at the top, which comes along where there is none; where that
    // has steps already, into a row of their own under it (siteFor).
    addSteps: (name) => screen.add({ tag: 'field', name }, '', null, { widget: 'statusbar' }),
    fieldOf: known.fieldOf,
    fieldsAt, // those the thing with this home is among, also where it is gone
    fieldsFor: known.fieldsFor,
    learnFields: known.learnFields,
    // What is picked is shown, has to be filled in or can only be read when these rules hold, { rules, any, beside }; without them it is
    // as the app has it.
    setWhen(attribute, when) {
      const { picked } = screen
      const next = (changes) => withWhen(changes, picked, attribute, when)
      return when && attribute !== 'required' ? screen.takeAway(next, attribute === 'invisible' ? 'when' : attribute) : screen.change(next)
    },
    learnOffers: buttons.learnOffers,
    learnLabels: buttons.learnLabels,
    // What a new element does, as a sentence; '' for one that is only there to be seen.
    deed: (made) => (made.tag === 'button' ? deedOf(made, screen, (model, field) => screen.labels[model]?.[field] || field) : ''),
    // Where the engine makes a button for this by itself, with a number on it, that one is picked, and shown again if it was hidden: true
    // then, and no other is needed.
    showCounted(work) {
      const home = countedFor(work, screen)
      if (!home || !screen.nodeOf(home)) {
        return false
      }
      if (hiddenBy(screen.wanted()).some((one) => samePlace(one, home))) {
        screen.change((changes) => withAttribute(changes, home, 'invisible', '', ''))
      }
      Object.assign(screen, { picked: home, tab: 'edit' })
      notify(t('This button is there already. Here it is.'))
      return true
    },
    // The button that is picked does this from now on. One that opens what belongs to the record stands elsewhere than the
    // others: with its words and its roles it goes there.
    setWork(work) {
      if (screen.showCounted(work)) {
        return
      }
      const { picked } = screen
      const { ask, does } = madeAs(screen.wanted(), picked)
      const element = { tag: 'button', name: picked.name, ...work, ...(ask ? { ask } : {}) }
      const site = [does, work.does].filter((one) => one === 'linked').length === 1 ? siteFor(screen, element) : null
      screen.change((changes) => (site ? insteadOf(putIn(putBack(changes, picked), element, site), changes, picked) : remade(changes, picked, { ...NO_LEAD, ...work })))
    },
    takeOff() {
      const { picked } = screen
      screen.takeAway((changes) => (picked.added ? putBack(changes, picked) : without(changes, picked)), 'off')
      screen.picked = null
    },
    pickedNode: () => screen.nodeOf(screen.picked),
    // What can be picked, for a list of it (PickList.vue).
    standing: () =>
      pickable(screen.arch).map(({ node, depth }) => {
        const home = screen.homeOf(node)
        return { key: keyOf(home), node, depth, label: screen.nameNow(home), icon: screen.kind === 'document' ? documents.kindOf(node).icon : node.tag === 'field' ? pictureFor(known.fieldOf(node)) : screen.pictures[node.tag] || 'form' }
      }),
    // What an element is called: as the apps ship it, or on the screen as it is now. One without a label of its own goes by
    // the first field in it.
    nameAt(home, node = home.added ? screen.nodeOf(home) : nodeAt(screen.shipped, home)) {
      if (screen.kind === 'document') {
        return documents.nameOf(node, home)
      }
      const labelOf = (one) => one.attrs.string || (one.tag === 'field' && known.fieldOf(one)?.label) || (one.tag === 'filter' && (screen.fields[one.attrs.date]?.label || one.attrs.name)) || ''
      const own = node ? labelOf(node) : ''
      const inside = node && !own && home.tag !== 'field' ? walk(node, ['field']).find((one) => one.tag === 'field' && labelOf(one)) : null
      return own || (inside ? t('{0} with "{1}"', KINDS[home.tag], labelOf(inside)) : home.tag === 'field' ? fieldsAt(home)[home.name]?.label || home.name : screen.names[home.tag])
    },
    nameNow: (home) => screen.nameAt(home, screen.nodeOf(home)),
    areGone: (roles) => areGone(roles, screen.roles),
    roleName: (key) => roleCalled(key, screen.roles),
    sentences() {
      const looked = draft.unsure ? [draft.unsure] : []
      const before = asHomes(screen.shipped, draft.published.content || [])
      const stateWith = (changes) => stateOf(screen.kind, screen.archOf(changes), screen.fields)
      const whole = FIGURES[screen.kind] ? figureSentences(screen.kind, stateWith(before), stateWith(screen.homes), screen.fields) : []
      // What was taken off again is called what it was called.
      const calledNow = (home) => (home.added && !screen.nodeOf(home) && before.find((one) => one.attribute === 'string' && isAbout(one, home))?.value) || screen.nameAt(home)
      const tableOf = (home) => calledNow({ tag: 'field', name: home.lines, nth: 1 })
      const nameOf = (home) => (home.lines ? t('{0} ({1})', calledNow(home), tableOf(home)) : calledNow(home))
      if (screen.kind === 'document') {
        return [...looked, ...documents.sentences(screen.homes, before, nameOf)]
      }
      // What a chart or a board is drawn by was said already.
      const isOther = (changes) => (FIGURES[screen.kind] ? staying(screen.kind, changes) : changes)
      const lost = screen.kind === 'search' ? daysLost(screen, before) : []
      return [...looked, ...whole, ...lost, ...sentences(isOther(screen.homes), isOther(before), nameOf, screen.roleName, screen.deed, saidOnScreens({ call: nameOf, fieldsFor: fieldsAt, fields: screen.fields }))]
    },
    // The same as the parts they are about, where the paper of the company is changed as well: [{ label, sentences }], else null.
    sentenceParts() {
      const isPaperChanged = papers.draft.ready && papers.draft.changed
      const own = { label: drafts.histories?.[0].label, sentences: draft.changed ? screen.sentences() : [] }
      return isPaperChanged ? [own, { label: drafts.histories[1].label, sentences: papers.sentences() }].filter((part) => part.sentences.length) : null
    },
    // The history of a document is that of its paper too.
    learnHistory: () => (screen.kind === 'document' ? papers.open().catch(() => null) : null), // whoever may not arrange the paper has the one
    whenSeen: () => (screen.kind === 'document' ? t('The next time somebody prints it. What was printed stays as it is.') : ''),
    async published() {
      if (screen.kind !== 'document') {
        return t('Published. Everybody sees it now.')
      }
      await attempt(() => documents.learn(screen.action.res_model)) // it may be called otherwise now, and be new in the Print menu
      return t('Published. The next one that is printed looks like this.')
    },
    // The document or the form is shown with this record from now on: { id, values }.
    async show(record) {
      screen.record = record
      if (screen.kind !== 'document') {
        screen.version += 1
        return
      }
      const { later, record: shown } = screen
      const sheet = await sheetOf(later.seen)
      if (screen.record === shown && screen.later === later) {
        Object.assign(screen, { later: markRaw({ ...later, sheet }), version: screen.version + 1 })
      }
    },
    putBack(home = screen.picked) {
      const next = (changes) => putBack(changes, home)
      return home.added ? screen.takeAway(next, 'off', home) : screen.change(next)
    },
    key(event) {
      const { key, target } = event
      if (key === 'Escape' && screen.picked) {
        Object.assign(screen, { picked: null, typing: null })
        return true
      }
      // Enter presses the button that has the keys: it is for a name only while nothing has them.
      if (key === 'F2' || (key === 'Enter' && target === document.body)) {
        return rename(screen)
      }
      return key === 'Delete' || key === 'Backspace' ? hideHere(screen) : false
    },
    help: { keys: [[t('F2 or Enter'), t('Give what is picked another name')], [t('Delete'), t('Hide what is picked')], [t('Escape'), t('Pick nothing')]] },
  })

  // What was published changed what other screens are compared with.
  watch(() => draft.published.number, neededBy.forget)
  // Undo, an older version, a draft thrown away: the screen follows whatever the draft says. Where an app changed the screen itself
  // meanwhile, it is read anew.
  watch(
    [() => draft.content, () => draft.state],
    async ([changes, now]) => {
      asked.forget() // what was asked for went on from what stood before
      if (!draft.ready || !screen.address) {
        return
      }
      if (now !== screen.state) {
        await attempt(() => screen.open(screen.address))
        return
      }
      const arch = await attempt(() => lookOf(changes).catch(() => leaveOutLost(changes)))
      const later = arch && (await laterOf(arch, changes))
      await attempt(() => Promise.all([buttons.learnWork(changes), ...(arch ? [known.learnLines(arch)] : [])]))
      if (arch && draft.content === changes && screen.arch !== arch) {
        Object.assign(screen, { arch, later, now: markRaw(whereabouts(screen.shipped, changes)), version: screen.version + 1 })
      }
    },
  )
  return screen
}
