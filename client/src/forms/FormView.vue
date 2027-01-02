<script>
// One record, drawn from the model's form view. The form is always open for
// typing; Save and Discard appear once something changed. Above it, the breadcrumbs: the
// screens the person came through, each a way back. The same form stands in a window over a
// screen (`inWindow`, ActionWindow.vue): without all that, with its buttons at the foot.
import { computed, markRaw, onBeforeUnmount, onMounted, provide, reactive, ref, watch } from 'vue'
import { onBeforeRouteLeave, onBeforeRouteUpdate, RouterLink, useRoute, useRouter } from 'vue-router'

import { api, session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import FormNode from './FormNode.vue'
import { canPress, headerButtons, isHidden, wordsOf } from './buttons.js'
import { changedValues, defaultsOf, keptAnswers, missingFields, proposedBy, reactions, startingValues } from './editing.js'
import { registerUnsaved, settleUnsaved } from './leaving.js'
import { isComparable, requestsOfForm } from './saving-once.js'
import { IN_BAR, formOverflow, mainFirst } from './overflow.js'
import { device } from '../shared/device.js'
import { troubledIn } from './date-troubles.js'
import { lineCommands, missingInLines, showPageOf, troubledLine } from './lines.js'
import { idsOf, isMany, sameValue } from '../shared/format.js'
import { useLive } from '../server/live.js'
import { formatNumber } from '../server/moments.js'
import { leaveFor, pageIn } from '../chatter/sign-in.js'
import { smartButtons } from './smart-buttons.js'
import { print, printing } from '../documents/printing.js'
import PrintButton from '../documents/PrintButton.vue'
import { boundTo, followAction, linkedAction, openAction } from '../shared/actions.js'
import { isAgreed } from '../shared/agreed.js'
import { withCurrencies } from '../shared/money.js'
import { attempt, flashSaved, forgetCurrencies, forgetPictures, loadAction, notify, rememberName, selfMayHaveChanged, showWarning, state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { questions } from '../shared/newest.js'
import { partFor } from '../shared/own-parts.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { depthOfTrail, listOf, madeHere, routeOf, sameScreen, standingBelow, startsWith, typedBefore, wayBack, withLink, withRecord } from '../shared/trail.js'
import { askedByPress, fieldNames, isDoing, offered } from '../views/views.js'
import { findAll } from '../views/xml.js'
import { givenForLife } from '../shared/for-life.js'
import DialogBox from '../shared/DialogBox.vue'
import FaceMark from '../shared/FaceMark.vue'
import FieldValue from '../fields/FieldValue.vue'
import GearMenu from '../search/GearMenu.vue'
import LowBar from '../shared/LowBar.vue'
import SmartButtons from './SmartButtons.vue'

// The forms on screen by the record they show. A button on a new record saves it first, which puts that record's own form in
// this one's place: what the button did is read there.
const onScreen = new Map()

const copy = (value) => JSON.parse(JSON.stringify(value))

export default {
  name: 'FormView',
  components: { DialogBox, FaceMark, FieldValue, GearMenu, LowBar, PrintButton, RouterLink, SmartButtons },
  // action: the window action the record was opened in, or nothing for a record reached through a link
  props: { model: String, screens: Object, recordId: Number, action: Object, trail: Object, crumbs: Array, inWindow: Boolean },
  emits: ['done'],

  // in a window: it is closed, with what is to be shown next (actions.js) or nothing
  setup(props, { emit, expose }) {
    const route = useRoute()
    const router = useRouter()
    const { model, screens, recordId, inWindow, action } = givenForLife(props, 'model', 'screens', 'recordId', 'inWindow', 'action')
    const { fields, form: arch } = screens
    const names = fieldNames(arch, fields).filter((name) => fields[name])
    // A model whose records can be archived: the form reads `active` too, for its Archive button.
    const archivable = Boolean(fields.active) && fields.active.type === 'boolean'
    if (archivable && !names.includes('active')) {
      names.push('active')
    }
    const needed = withCurrencies(names, fields) // read with them, and never saved: how the amounts among them are written
    const version = ref(0) // the form is drawn afresh after each load
    // What the action gives new records: {'default_kind': 'company'}, as in Odoo.
    const { n, ...query } = inWindow ? {} : route.query // `n`: what this new record starts with (trail.js)
    // What a screen of this page put there is given as the action's own is. Anything else came with a link somebody sent
    // (problem 518): a proposal, laid over the form and named above it, that reaches the server only when the person
    // presses Save. A form of users, roles or rights takes nothing from an address at all.
    const said = screens.guardsAccess ? {} : startsWith({ n })
    const own = madeHere({ n })
    const starts = Object.entries(own ? said : {}).map(([key, value]) => [`default_${key}`, value])
    const defaults = { ...defaultsOf(action), ...Object.fromEntries(starts) }
    const fromLink = ref([]) // the fields a link filled in, while the record is not saved
    const missing = ref(false)
    let original = {}
    let begun = {} // what a new record showed when its form opened: not yet a change of the person's
    let chosen = new Set() // the fields of a new record given a value since then, typed or set by the model's reactions
    const newer = ref(null) // the record was saved since, by someone else or elsewhere while typing here: { who }, with its `id` where this form made it
    // A save the server refused because somebody saved since: { message, by, theirs: { field: value } }.
    // The fields keep what was typed here until the person chooses theirs or mine for each.
    const clash = ref(null)
    // What is not known, told until it is: { text, isSave }. `isSave`: a save may have been kept, and Save finds out.
    const unsure = ref(null)
    const requests = requestsOfForm(model)
    onBeforeUnmount(requests.stop)
    const live = useLive()
    let leaving = false
    const may = offered(arch, screens.may) // what the user may do with these records, and the form offers

    const boxed = smartButtons(arch)

    // What the fields and buttons inside the form work with; what they may do is added where it is defined, further down.
    const form = reactive({
      model,
      fields,
      arch, // the view's tree: a <label for="..."> finds the attributes of the field it names there
      values: {},
      id: recordId,
      // Nothing can be typed into a record the user may not change, or a new one they may not make.
      locked: computed(() => (form.id ? !may.write : !may.create)),
      lifted: markRaw(new Set(boxed.map(({ node }) => node))), // the smart buttons: drawn above the form and not in it
      busy: true,
      touched: 0,
      lines: {}, // one2many field -> [{ key, id, values, original, removed }]
      lineFields: {}, // one2many field -> the fields of its lines
      lineLists: markRaw({}), // one2many field -> { columns(), canAdd() }: what its list shows, and whether a line can be added (X2manyList.vue)
      lacking: null, // the empty cell of a line that held up the last save: { list, key, column, label } (lines.js)
      waits: markRaw(new Set()), // what saving waits for: files on their way, asked by calling each
      unheard: markRaw(new Map()), // field, or line and field -> asks the model again what follows from it, where no answer came to that
      inWindow,
      tabs: inWindow ? {} : (state.pages[route.path] ||= {}),
      setValue(name, value) {
        form.values[name] = value
        form.touched += 1
        chosen.add(name)
      },
      documents: screens.documents || [], // what the record can be printed as
      printers: screens.printers || [], // and where, besides this computer
      letterWanted: null, // { text, document }: what a button asks the chatter to get ready (letters.js)
      ask: live.ask, // for what the form shows of other records, its lines: followed as the record is
    })
    const linkNote = computed(() => {
      if (fromLink.value.length) {
        return t('The link you opened filled in: {0}. Look at it: nothing is saved until you press Save.', fromLink.value.map((name) => fields[name].label).join(', '))
      }
      return !form.id && n && !own && version.value ? t('The link you opened wanted to fill in this form. Nothing was taken from it.') : ''
    })
    // The bug menu's view of this form: the fields and view it was given, and the record it holds.
    if (!inWindow) { // the bug menu is about the screen under a window
      useDebugScreen({
        model,
        viewType: 'form',
        viewId: (screens.ids && screens.ids.form) || 0,
        actionId: action ? Number(action.id) || 0 : 0,
        fields,
        record: () => (form.id && version.value && !missing.value ? { ...form.values, id: form.id } : null),
      })
    }

    function isOne2many(name) {
      return fields[name].type === 'one2many'
    }

    // A save that may have been kept is something to save until that is known, also where all was put back to what it was.
    const dirty = computed(() => {
      void form.touched
      if (unsure.value?.isSave || names.some((name) => !isOne2many(name) && !sameValue(form.values[name], (form.id ? original : begun)[name], fields[name]))) {
        return true
      }
      return Object.keys(form.lines).some((name) => lineCommands(form, name).length > 0)
    })
    // What the record is called: its name, or else the first text the form shows of it. A mark alone ("/", before a number is given) is no name.
    const title = computed(() => {
      const texts = ['name', 'display_name', ...names.filter((name) => fields[name].type === 'char')].map((name) => form.values[name])
      return texts.find((text) => typeof text === 'string' && /[\p{L}\p{N}]/u.test(text)) || (form.id ? `#${form.id}` : t('New'))
    })

    const setBusy = (on) => {
      form.busy = on
    }
    const setId = (id) => {
      form.id = id
    }
    const lookFirst = () => t('This record was changed meanwhile. Look at it before you press again.')
    const isOfButton = () => Boolean(unsure.value) && !unsure.value.isSave
    // The record was read again: whether a save was kept can be seen in it, and what a button did is for the person to look at.
    const settleUnsure = () => (unsure.value = isOfButton() ? { text: lookFirst() } : null)
    const forgetUnsure = () => (unsure.value = null)
    const reads = questions()
    let shown = false // read once already: a later read is a re-read
    // The record with its stamp. One that is gone and one the person may not read (another company's, say) are answered alike, and
    // shown alike: it is not there. The stamp comes in the same answer, taken before the values: where somebody saves at that very
    // moment it is the older one, and a save that brings it is out of date.
    const readRecord = (ask, id) =>
      ask(model, 'read', { ids: [id], stamps: true, fields: [...new Set([...needed, ...['write_uid', 'write_date'].filter((name) => fields[name])])] }).catch((problem) => (problem.status === 403 || problem.status === 404 ? { records: [] } : Promise.reject(problem)))
    // Draws the form with these values, and nothing typed into it.
    function show(values) {
      for (const key of Object.keys(form.values)) {
        delete form.values[key]
      }
      Object.assign(form.values, values)
      chosen = new Set(form.id ? [] : typedBefore({ n }))
      form.lines = {}
      form.unheard.clear()
      form.touched = 0
      shown = true
      version.value += 1
    }
    function showRecord([values]) {
      needed.filter((name) => values[name] === undefined).forEach((name) => (values[name] = isMany(fields[name]) ? [] : null))
      original = copy(values)
      show(values)
      rememberName(model, form.id, title.value) // what a breadcrumb leading back here says
    }
    async function load(mine) { // `mine`: for what the person changed themselves
      const isWanted = reads.begin()
      setBusy(true)
      newer.value = null
      clash.value = null
      live.begin()
      const wasTyped = !shown || dirty.value
      await attempt(async () => {
        if (form.id) {
          const got = await readRecord(live.ask, form.id)
          if (!isWanted()) {
            return
          }
          if (got.records.length === 0) {
            missing.value = true
            return
          }
          if (dirty.value && !wasTyped) {
            // Typed into while it was read again (news of a save came as the person began): what they typed stays, and
            // they are told the record changed.
            newer.value = mine ? null : { who: '' }
            return
          }
          if (requests.see(got)) {
            settleUnsure()
          }
          showRecord(got.records)
          return
        }
        const start = await startingValues(model, fields, needed, defaults, { saved: names })
        if (!isWanted()) {
          return
        }
        const proposed = own ? {} : proposedBy(said, fields, names, arch, start.values)
        const values = { ...start.values, ...proposed }
        original = copy(start.own)
        begun = copy(values)
        typedBefore({ n }).forEach((name) => (begun[name] = null)) // typed on the screen before: not to be lost by leaving
        fromLink.value = Object.keys(proposed)
        showWarning(start.warning)
        show(values)
      })
      if (isWanted()) {
        setBusy(false)
      }
    }

    function changes() {
      const lines = names.filter(isOne2many).map((name) => [name, lineCommands(form, name)])
      return { ...changedValues(form.values, original, fields, names, new Set(form.id ? [] : [...chosen, ...fromLink.value])), ...Object.fromEntries(lines.filter(([, commands]) => commands.length)) }
    }

    // One save at a time: a second press, or leaving while one is under way, waits for that one, so
    // that a new record is never made twice. `goingOn`: the person is on their way to another screen.
    let saving = null
    let goingOn = false
    // A form of roles or access: what saving it would take from the person is said while they fill it in, and asked once more
    // when they save (the server refuses such a save until they say to save anyway).
    const accessNote = ref('')
    const losing = ref('') // what the server said when it refused the save
    let anyway = false
    function showClash(problem) {
      const details = problem.details || {}
      clash.value = { message: problem.message, by: details.by || null, theirs: details.theirs || {} }
    }
    // The record is read again and the person is told to look at it: what they asked for may have been done before.
    async function showAndTell() {
      await load()
      unsure.value = missing.value ? null : { text: lookFirst() }
      return null
    }
    // The record was saved since the form read it, or is the one an earlier try of this form made. Gives it where all that is to be
    // saved is in it; else null, and the person looks first: at theirs and mine, or, as new lines may be in it already, at the new
    // version. `values`: what is to be saved.
    // review: a save of lines counts as kept where the person wrote last, since this version, and it is as it was sent: a change of
    // their own in another tab, while this save never came, looks the same
    async function meet(id, values) {
      const got = await readRecord(api.model, id)
      const [now] = got.records
      if (!now) {
        unsure.value = { text: t('This record is gone, so what you typed cannot be saved. It stays here until you leave.') }
        return null
      }
      if (form.id && !Object.keys(values).length) {
        return showAndTell()
      }
      const inQuestion = [...new Set([...Object.keys(values), ...requests.sentFields()])] // also what was sent and has been put back since
      const hasLines = inQuestion.some(isOne2many)
      const inOrder = (name, value) => (fields[name].type === 'many2many' ? idsOf(value).sort((one, other) => one - other) : value)
      const others = inQuestion.filter((name) => !isOne2many(name) && !sameValue(inOrder(name, now[name]), inOrder(name, form.values[name]), fields[name]))
      const isMine = Boolean(now.write_uid) && now.write_uid.id === session.user?.uid
      if (!others.length && (!hasLines || (isMine && requests.isWrittenSince(now) && requests.wasSent(values)))) {
        return { id }
      }
      const who = (!isMine && now.write_uid?.name) || ''
      const ofSave = who ? t('{0} saved this record since. It is not known whether your save was kept before that.', who) : t('This record was saved since it was shown here. It is not known whether that was this save.')
      const message = isOfButton() ? lookFirst() : ofSave
      if (hasLines) {
        newer.value = { who, id }
        unsure.value = { text: message, isSave: !isOfButton() }
        return null
      }
      const typed = others.map((name) => [name, form.values[name], original[name] ?? null])
      setId(id)
      requests.see(got)
      settleUnsure()
      clash.value = { message, by: null, theirs: Object.fromEntries(others.map((name) => [name, copy(now[name])])) }
      showRecord(got.records)
      typed.forEach(([name, value, was]) => {
        form.setValue(name, value)
        if (!sameValue(value, was, fields[name])) {
          original[name] = was // until the person has chosen, the server asks as it does of any save
        }
      })
      return null
    }
    // Nothing was saved, as what somebody else did to the lines or links would be lost: the person looks, or saves over it.
    function tellOfLines(who) {
      newer.value = { who }
      unsure.value = { text: t('Not saved: this record was changed since it was shown here. What you typed stays. Press Save again to save it over the change.'), isSave: true }
      return null
    }
    // Saves the values. Gives the record, or null where the person is to do something about it first, and was told.
    async function send(values) {
      const asked = anyway ? { lose_own_access: true } : {}
      if (!form.id) {
        const made = await requests.create({ values, context: { ...defaults, ...asked } }) // never what a link proposed: that is in `values`, as the person saved it
        forgetUnsure()
        return made.kept_before && !requests.wasSent(values) ? meet(made.id, values) : made
      }
      if (Object.keys(values).length || unsure.value?.isSave) {
        try {
          await requests.write(form.id, { values, was: valuesAsShown(values, original, fields), ...(anyway ? { context: asked } : {}) })
        } catch (problem) {
          const [now] = (problem.kind === 'OutOfDate' && problem.details.records) || []
          if (problem.kind === 'OutOfDate' && (requests.isInDoubt() || !now)) {
            return meet(form.id, values)
          }
          if (!now || isComparable(values)) {
            throw problem
          }
          return tellOfLines(now.write_uid?.name || '')
        }
      }
      return { id: form.id }
    }
    // Shows why a save was not done, or may not have been, where the person is to settle that; any other problem goes on.
    function tellOf(problem) {
      if (requests.isInDoubt() && (problem.unanswered || problem.status >= 500)) {
        unsure.value = { text: t('It is not known whether this was saved. Press Save to find out.'), isSave: true }
      } else if (problem.kind === 'ChangedMeanwhile') {
        showClash(problem)
      } else if (problem.kind === 'LosesOwnAccess') {
        losing.value = problem.message
      } else {
        throw problem
      }
    }

    // The model's own reactions to a change (its onchange methods): what they set is taken over,
    // then what they warned is shown. What a link proposed and the person left as it was is not told to the model, nor
    // changed by it: it goes to the server with Save alone.
    let reacting = null // all of them that are under way: saving waits for what they set
    // Asks again for those no answer came to. Gives whether all are known now: without them the record would lack what the model sets.
    async function hearAgain() {
      const asks = [...form.unheard.values()]
      form.unheard.clear()
      await Promise.all(asks.map((ask) => ask()))
      return form.unheard.size === 0
    }
    // The record of a form that was a new one's has a form of its own.
    async function goToRecord(id) {
      leaving = true
      await router.replace(routeOf(withRecord(props.trail, id), query))
    }
    async function keep() {
      setBusy(true)
      const arrived = await Promise.all([...form.waits].map((settled) => settled()))
      await reacting
      const isHeard = await hearAgain()
      setBusy(false)
      if (!isHeard) {
        notify(t('Nothing was saved: the server did not say what follows from what you typed. Press Save to ask it again.'))
        return false
      }
      if (arrived.includes(false)) {
        notify(t('A file did not arrive: try it again, or take it off'))
        return false
      }
      const empty = missingFields(form.values, fields, names, arch)
      const { lists, cell } = missingInLines(form, names)
      form.lacking = cell
      if (empty.length || lists.length || cell) {
        const inLine = cell ? [`${fields[cell.list].label}: ${cell.label}`] : []
        notify(t('Fill in: {0}', [...[...empty, ...lists].map((name) => fields[name].label), ...inLine].join(', ')))
        if (cell) {
          showPageOf(form, cell.list)
        }
        return false
      }
      const troubled = troubledIn(arch, fields, form.values, form.id ? original : {}) || troubledLine(form)
      if (troubled) {
        notify(troubled.words)
        showPageOf(form, troubled.name)
        return false
      }
      setBusy(true)
      let saved = false
      let clashed = false
      await attempt(async () => {
        const made = await send(changes()).catch(tellOf)
        if (!made) {
          clashed = !losing.value
          return
        }
        const before = form.id
        setId(before || (goingOn ? 0 : made.id)) // should the person come back to this form, it is a new record's still, and finds the one it made
        fromLink.value.forEach((name) => chosen.add(name)) // the person saved it: it is theirs now
        fromLink.value = []
        if (goingOn) {
          // another screen comes
        } else if (!recordId && !inWindow) {
          await goToRecord(made.id)
        } else {
          await load()
          if (requests.isInDoubt() && !missing.value) { // what was typed stays, and Save goes on from there
            setId(before)
            unsure.value = { text: t('This was saved, but the record could not be read again, and nothing else was done. Press Save to read it.'), isSave: true }
            clashed = true
            return
          }
        }
        saved = true
        accessNote.value = ''
        forgetPictures(model)
        forgetCurrencies(model)
        flashSaved()
        await selfMayHaveChanged(model)
      })
      setBusy(false)
      // A clash keeps what was typed, and so does a save that may have been kept: neither is a refusal that puts a widget's value back.
      return clashed ? undefined : saved
    }
    function save(staying = true) {
      goingOn ||= !staying
      saving ||=
        keep().finally(() => {
          saving = null
          goingOn = false
        })
      return saving
    }
    // Logging out, changing the password, the language or the companies replaces the form without
    // the router asking: these ask about its edits through the same question.
    if (!inWindow) {
      onBeforeUnmount(registerUnsaved(() => dirty.value && !form.locked, () => save()))
    }
    let checking = 0
    const checks = questions()
    watch(
      () => [form.touched, dirty.value],
      () => {
        clearTimeout(checking)
        const isWanted = checks.begin() // what an earlier change would have taken is not said of this one
        if (!screens.guardsAccess || !dirty.value) {
          accessNote.value = ''
          return
        }
        checking = setTimeout(async () => {
          const got = await api.model(model, 'check_save', { ...(form.id ? { id: form.id } : {}), values: changes() }).catch(() => null)
          if (isWanted()) {
            accessNote.value = (got && got.warning) || ''
          }
        }, 400)
      },
    )
    function saveAnyway() {
      losing.value = ''
      anyway = true
      save().finally(() => {
        anyway = false
      })
    }
    // What the server said changed since this form was read: each field keeps what was typed here,
    // the panel shows theirs and mine, and the person chooses for each field or for all.
    const clashFields = computed(() => (clash.value ? Object.keys(clash.value.theirs) : []))
    function forgetClash(name) {
      const theirs = { ...clash.value.theirs }
      delete theirs[name]
      clash.value = Object.keys(theirs).length ? { ...clash.value, theirs } : null
    }
    // Keep mine: the next save says this screen showed their value for the field, so a third
    // person's save in it is still caught.
    function keepMine(name) {
      if (!clash.value || !Object.hasOwn(clash.value.theirs, name)) {
        return
      }
      // review: a third person's save between the question and the answer: that what counts as seen is what the person was shown
      original[name] = copy(clash.value.theirs[name])
      form.touched += 1
      forgetClash(name)
    }
    // Take theirs: the field takes their value and is no longer changed.
    function takeTheirs(name) {
      if (!clash.value || !Object.hasOwn(clash.value.theirs, name)) {
        return
      }
      const theirs = copy(clash.value.theirs[name])
      original[name] = copy(theirs)
      form.setValue(name, theirs)
      forgetClash(name)
    }
    function keepAllMine() {
      if (!clash.value) {
        return
      }
      for (const [name, value] of Object.entries(clash.value.theirs)) {
        original[name] = copy(value)
      }
      clash.value = null
      form.touched += 1
    }
    function takeAllTheirs() {
      if (!clash.value) {
        return
      }
      for (const [name, value] of Object.entries(clash.value.theirs)) {
        const theirs = copy(value)
        original[name] = copy(theirs)
        form.setValue(name, theirs)
      }
      clash.value = null
    }

    // One screen back along the trail: the list, or the record this one was reached from.
    const back = () => router.push(wayBack(props.trail, depthOfTrail(props.trail) - 1, route.query))

    // Asks before the form is left while it is not known what was kept.
    const mayLeave = () => sure(t('Discard it? It is not known whether what you did here was kept.'), t('Discard'), true)
    async function discard() {
      if (requests.isUnanswered() && !(await mayLeave())) {
        return undefined
      }
      unsure.value = null
      if (inWindow) {
        return emit('done')
      }
      if (!form.id) {
        leaving = true
        return back()
      }
      return load()
    }

    // Asks for something of the record as it was read, once. Gives null where the person is to look first, and was told: an earlier
    // press may have done it, and the record is read again, or no answer came to this one. Nothing can be typed or pressed meanwhile.
    async function askRecord(what, body) {
      setBusy(true)
      try {
        if (leaving) { // a new record was saved first, and its own form stands in this one's place, which has not read it
          requests.see(await readRecord(api.model, form.id))
        }
        const got = await requests.once(what, form.id, body)
        unsure.value = null
        return got
      } catch (problem) {
        if (problem.kind === 'OutOfDate') {
          return showAndTell()
        }
        if (!problem.unanswered || !requests.isInDoubt() || leaving) { // that one shows no notice of this one's
          throw problem
        }
        unsure.value = { text: t('It is not known whether this was done. Press the same again to find out: it is not done twice.') }
        return null
      } finally {
        setBusy(false)
      }
    }

    async function remove() {
      if (!(await sure(t('Delete this record? This cannot be undone.'), t('Delete'), true))) {
        return
      }
      const mayBeDone = requests.isInDoubt()
      const done = await attempt(async () => {
        if (!(await askRecord('unlink')) && !(mayBeDone && missing.value)) { // one that is gone after a try without an answer was deleted
          return false
        }
        await selfMayHaveChanged(model)
        return true
      })
      if (done) {
        leaving = true
        back()
      }
    }

    // Archived records leave the lists but are kept; the same button brings one back.
    async function archive() {
      const hide = form.values.active !== false
      if (hide && !(await sure(t('Archive this record? It leaves the lists and can be brought back.'), t('Archive')))) {
        return
      }
      const values = { active: !hide }
      const done = await attempt(() => askRecord('write', { values, was: valuesAsShown(values, original, fields) }))
      if (done && hide) {
        leaving = true
        back()
      } else if (done) {
        await load()
      }
    }

    // A copy of the record, opened: what it has to differ in the model says itself ("Desk (copy)").
    async function duplicate() {
      const made = await attempt(() => askRecord('copy'))
      if (made) {
        router.push(routeOf(withRecord(props.trail, made.ids[0]), query))
      }
    }
    const settled = computed(() => Boolean(form.id) && !missing.value && !dirty.value && !form.busy)

    // The screen as it stands, for what a button or an action opens next.
    const opening = () => ({ trail: props.trail, id: form.id, query: route.query, reload: () => (onScreen.get(`${model},${form.id}`) || load)() })
    async function runBound(id) {
      const done = await attempt(() => askRecord('run_action', { action: id }))
      if (done) {
        followAction(done.result, opening())
      }
    }
    const gear = computed(() => [
      ...(settled.value ? [printing(model, form.documents, [form.id], screens.printers)] : []),
      {
        items:
          settled.value
            ? [...(may.duplicate && action ? [{ label: t('Duplicate'), run: duplicate }] : []), ...(archivable && may.write ? [{ label: form.values.active === false ? t('Unarchive') : t('Archive'), run: archive }] : [])]
            : [],
      },
      // The server actions offered for this model's forms: run on this record, then the form is read again.
      { items: settled.value ? boundTo(screens.actions, 'form').map((one) => ({ label: one.name, run: () => runBound(one.id) })) : [] },
    ])

    // A new record a link filled in is saved by nothing but Save: a button or a link of the form says so and does nothing.
    function waitsForSave() {
      if (fromLink.value.length) {
        notify(t('A link filled in part of this record. Look at it and press Save first.'))
      }
      return fromLink.value.length > 0
    }
    // Saves what was typed before something else is done with the record. Gives whether that can go on.
    const isKept = async () => !waitsForSave() && ((!dirty.value && Boolean(form.id)) || Boolean(await save()))

    // What the kinds of buttons do that call no method: an action is opened, or the chatter asked for a letter.
    async function openNext(asking) {
      const next = await attempt(asking)
      await (next && (inWindow ? emit('done', next) : openAction(next, opening())))
    }
    // The record as a document, or the records one of its fields lists: a window has said all it had to, and closes.
    async function printAsked({ name, records }) {
      // asked once: what is printed is what the field lists at the press
      const read = records && (await attempt(() => api.model(model, 'read', { ids: [form.id], fields: [records] })))
      if (records && !read) {
        return
      }
      const printed = await (records ? print(fields[records].model, read.records[0][records], Number(name)) : print(model, [form.id], Number(name)))
      if (printed && inWindow) {
        emit('done')
      }
    }
    const OPENS = new Map([
      ['action', ({ name }) => openNext(() => loadAction(Number(name)))],
      ['linked', (attrs) => openNext(() => linkedAction(attrs, form.id, title.value))],
      ['print', printAsked],
      ['email', ({ name, document }) => Object.assign(form, { letterWanted: { text: Number(name), document: Number(document) } })],
    ])
    // After a button of the record's own: when that deleted it, back to where it was opened from, as after Delete.
    async function loadOrLeave() {
      await opening().reload()
      if (missing.value) {
        leaving = true
        back()
      }
    }
    // A button of the view: <button name="confirm" type="object"/> calls the model's method on this record, and
    // name="ir.actions.server,12" runs that action on it, as its entry of the Actions menu does; type="email" has the
    // chatter get a letter ready, to be read and sent there; special="cancel"
    // drops what was typed and special="save" keeps it, each closing a window it stands in.
    async function press(node) {
      if (node.attrs.special === 'cancel') {
        discard()
        return
      }
      if (!(await isAgreed(node.attrs))) {
        return
      }
      if (waitsForSave() || ((dirty.value || !form.id) && !(await save()))) {
        return
      }
      if (node.attrs.special === 'save') {
        emit('done')
        return
      }
      if (OPENS.has(node.attrs.type) && !isDoing(node)) {
        await OPENS.get(node.attrs.type)(node.attrs)
        return
      }
      const told = await attempt(() => askRecord(...askedByPress(node.attrs)))
      if (told === null) {
        return
      }
      if (told && pageIn(told.result)) {
        setBusy(true) // until the other page is there
        if (!(await leaveFor(told.result))) {
          await load()
        }
        return
      }
      if (told && inWindow) {
        emit('done', told.result)
        return
      }
      await followAction(told && told.result, told ? { ...opening(), reload: loadOrLeave } : opening())
    }

    // What a button for these lines asks of their own model, a method or a kept action. A window stays, and is read again, unless
    // that has something to open. `line`: { model, id } where it is for one alone, which that is then opened from.
    async function askLines({ attrs }, linked, ids, line = null) {
      const [what, body] = askedByPress(attrs)
      const told = await attempt(() => api.model(linked, what, { ...body, ids }))
      if (told && inWindow && told.result && told.result.type) {
        emit('done', { ...told.result, line })
        return
      }
      // What was typed while it ran stays, and the person is told that the record changed.
      const reload = () => (dirty.value ? (newer.value = { who: '' }) : (inWindow ? load : opening().reload)())
      await followAction(told && told.result, { ...(line ? standingBelow(opening(), linked, line.id) : opening()), reload })
    }
    // A button for lines of the record that were ticked, once what was typed is saved.
    async function pressLines(node, linked, ids) {
      if ((await isAgreed(node.attrs)) && (await isKept())) {
        await askLines(node, linked, ids)
      }
    }
    // Finds a new line of the field `name` once the record is saved: of the lines it has by then and did not have before, the one in
    // the line's place, as they are made in the order they stand in. Gives its id, or 0 where there are more or fewer new ones than
    // were sent, as a method of the model made or dropped some: nothing is done to a line nobody chose.
    function finderOf(name, line) {
      const before = new Set(form.values[name] || [])
      const made = form.lines[name].filter((one) => !one.id && !one.removed)
      const place = made.indexOf(line)
      return async () => {
        // asked once: which line was made is found at the press, and nothing of it is drawn
        const got = await attempt(() => api.model(model, 'read', { ids: [form.id], fields: [name] }))
        const added = idsOf(got?.records[0]?.[name] || []).filter((id) => !before.has(id)).sort((one, other) => one - other)
        return added.length === made.length ? added[place] : 0
      }
    }
    // A button in the row of one line of the field `name`. A line that was not saved yet is saved first, with the record.
    async function pressLine(node, linked, name, line) {
      if (!(await isAgreed(node.attrs))) {
        return
      }
      const find = line.id ? () => line.id : finderOf(name, line)
      if (!(await isKept())) {
        return
      }
      const id = await find()
      if (!id) {
        notify(t('The line is saved, and nothing else was done. Press the button again.'))
        return
      }
      if (isDoing(node)) {
        await askLines(node, linked, [id], { model: linked, id })
        return
      }
      const next = await attempt(() => loadAction(Number(node.attrs.name)))
      await (next && (inWindow ? emit('done', { ...next, line: { model: linked, id } }) : openAction(next, standingBelow(opening(), linked, id))))
    }
    function onchange(name) {
      const asked = version.value
      form.unheard.delete(name)
      const heard = reactions(model, form.id, form.values, fields, needed.filter((key) => chosen.has(key) || !fromLink.value.includes(key)), name).then(({ values, warning, unanswered }) => {
        if (version.value === asked && unanswered) {
          form.unheard.set(name, () => onchange(name))
        } else if (version.value === asked) { // else the record was read again since: this is about what it was before
          const kept = keptAnswers(values, names, fields)
          Object.assign(form.values, kept)
          Object.keys(kept).forEach((key) => chosen.add(key))
          showWarning(warning)
        }
      })
      reacting = Promise.all([reacting, heard]).then(() => {})
      return reacting
    }
    // The records of the list this one was opened from: one before it and one after it, and from the last back to the first.
    const around = computed(() => (action && form.id && state.around.list === listOf(props.trail) ? state.around.ids : []))
    const place = computed(() => around.value.indexOf(form.id))
    const step = (by) => router.replace(routeOf(withRecord(props.trail, around.value[(place.value + by + around.value.length) % around.value.length]), query))
    // On a phone the buttons are in the bar at the bottom: Save and Discard while there is something to save, else the first
    // two of the view's header, or a new record where it has none. Everything else is in the one menu beside them.
    const headers = headerButtons(arch)
    const placeOf = new Map(headers.map(({ node }, at) => [node, at])) // two buttons may call the same method
    const unsaved = computed(() => (dirty.value || !form.id) && !form.locked)
    const pressable = computed(() => (missing.value || !version.value ? [] : mainFirst(headers.filter((one) => !isHidden(one, form.values)).map((one) => one.node))))
    const inBar = computed(() => (unsaved.value ? [] : pressable.value.slice(0, IN_BAR)))
    const another = () => router.push(routeOf(withRecord(props.trail, 'new'), query))
    const mayAdd = computed(() => Boolean(form.id && may.create && action))
    const overflow = computed(() =>
      formOverflow({
        busy: form.busy,
        buttons: pressable.value.filter((node) => !inBar.value.includes(node)).map((node) => ({ label: wordsOf(node, fields, form.values), run: () => press(node), disabled: !canPress(node) })),
        add: mayAdd.value && !unsaved.value && inBar.value.length > 0 ? { label: t('New'), run: another } : null,
        steps: place.value >= 0 && around.value.length > 1 ? { text: `${formatNumber(place.value + 1)} / ${formatNumber(around.value.length)}`, previous: () => step(-1), next: () => step(1) } : null,
        remove: form.id && !missing.value && may.unlink ? { label: t('Delete'), run: remove, danger: true } : null,
        gear: gear.value,
      }),
    )
    // One screen deeper: the record a link field points at. What was typed here is saved
    // first, as in Odoo, so that nothing is lost and the way back finds the record as left.
    async function openLink(linked, id) {
      if (!(await isKept())) {
        return
      }
      const from = props.trail.record === 'new' ? withRecord(props.trail, form.id) : props.trail
      await router.push(routeOf(withLink(from, linked, id), route.query))
    }
    Object.assign(form, {
      commit: onchange,
      // A press that is a whole change by itself (the next stage): the record is saved with it.
      settle: async (name) => {
        await onchange(name)
        return form.id ? save() : true
      },
      press,
      refresh: () => (dirty.value ? null : load()), // a widget changed the record on the server: read again, unless something is typed here
      pressLines,
      pressLine,
      openLink: inWindow ? null : openLink,
    })
    provide('form', form)
    live.follow(() => load(), {
      open: () => (form.id && !missing.value ? { model, id: form.id } : null),
      skip: () => form.busy, // its own save: read again in a moment
      news: (answers) => {
        // Of the record, only what the form shows; of its lines, anything.
        const differs = ({ action: how, answer, before, model: of }) => of !== model || how !== 'read' || !answer || !answer.records.length || needed.some((name) => !sameValue(before.records[0][name], answer.records[0][name], fields[name]))
        const [record] = answers.filter((one) => one.model === model && one.answer && one.answer.records.length).map((one) => one.answer.records[0])
        const different = answers.filter(differs)
        if (!different.length) {
          return
        }
        const writer = record && record.write_uid
        const was = answers.find((one) => one.model === model && one.before && one.before.records.length)?.before.records[0].write_uid
        const bySomebodyElse = Boolean(writer) && writer.id !== session.user?.uid && writer.id !== was?.id // saved by someone else as well
        // What the person did themselves (this save, a line, a button, another tab) is no news to them: it is simply shown.
        // While they are typing here that would throw it away: then saving or discarding reads the record again.
        if (different.every((one) => one.mine) && !bySomebodyElse) {
          if (!dirty.value) {
            load(true)
          }
          return
        }
        newer.value = { who: writer && session.user && writer.id !== session.user.uid ? writer.name || '' : '' }
      },
    })
    // Leaving a record with changes saves them, as Odoo does. What cannot be saved (a field
    // still empty, a refusal) keeps the person on it, told why; Discard is how changes are dropped. A new record nobody
    // typed in is not saved, whatever it was given to start with; one a link filled in is asked about first, and so is one of which
    // it is not known what was kept. A record that is gone holds nobody.
    // The router stays for `false` alone, and a save that leaves the person a choice gives nothing.
    const guard = async () => {
      if (leaving || missing.value) {
        return true
      }
      if (!dirty.value || form.locked) {
        return !requests.isUnanswered() || mayLeave()
      }
      return Boolean(await (fromLink.value.length || unsure.value ? settleUnsaved(() => save(false)) : save(false)))
    }
    if (!inWindow) {
      onBeforeRouteLeave(guard)
      onBeforeRouteUpdate((to, from) => sameScreen(to, from) || guard()) // Back to the same address (sheets.js): the form stays, with what was typed
    }
    // A new record asked for by its address, by someone who may not make one: back to the list.
    onMounted(() => (!form.id && !may.create && !inWindow ? back() : load()))
    onMounted(() => form.id && !inWindow && onScreen.set(`${model},${form.id}`, load))
    onBeforeUnmount(() => onScreen.get(`${model},${form.id}`) === load && onScreen.delete(`${model},${form.id}`))
    // The buttons at the foot of a window: the view's own, or Save and Discard.
    const foot = findAll(arch, 'footer')
    const keepAndClose = async () => (((dirty.value || !form.id) && !(await save())) ? undefined : emit('done'))

    // Puts the newer version in place of this one. What was typed here goes with it, so that is asked first.
    const showNewer = async () => {
      if (!dirty.value || (await sure(t('What you typed here and did not save is lost.'), t('Show the new version'), true))) {
        const before = form.id
        setId(before || newer.value.id)
        await (recordId || inWindow ? load() : goToRecord(form.id))
        if (requests.isInDoubt() && !missing.value) { // it could not be read: what was typed stays a new record's
          setId(before)
        }
      }
    }

    expose({ dirty: computed(() => dirty.value || Boolean(unsure.value)), form }) // a window asks before it closes over either
    return { boxed, foot, ViewNode: partFor('FormNode', FormNode), keepAndClose, live: live.state, newer, showNewer, linkNote, accessNote, losing, saveAnyway, unsure, clash, clashFields, keepMine, takeTheirs, keepAllMine, takeAllTheirs, arch, form, version, missing, dirty, title, may, state, gear, overflow, unsaved, inBar, placeOf, mayAdd, device, settled, save, discard, remove, back, another, around, place, step, formatNumber, t }
  },
}
</script>

<template>
  <div class="form-page">
    <div v-if="!inWindow" class="cp" :class="{'with-smart': boxed.length}">
      <div class="cp-left">
        <!-- Save and Discard stand where New stands, before the breadcrumbs: a button never moves with the length of a name. -->
        <LowBar>
          <template v-if="unsaved">
            <button class="btn primary" type="button" :disabled="form.busy" @click="save()">{{ t('Save') }}</button>
            <button class="btn" type="button" :disabled="form.busy" @click="discard">{{ t('Discard') }}</button>
          </template>
          <template v-else-if="device.phone && inBar.length"><component :is="ViewNode" v-for="node in inBar" :key="placeOf.get(node)" :node="node" /></template>
          <!-- On a phone the one filled button is what is done with this record; another record is not that. -->
          <button v-else-if="mayAdd" class="btn" type="button" :class="{primary: !device.phone}" :disabled="form.busy" @click="another">{{ t('New') }}</button>
          <GearMenu v-if="device.phone" class="form-overflow" :parts="overflow" :label="t('More actions')"><span class="more-mark" aria-hidden="true">⋯</span></GearMenu>
        </LowBar>
        <h1 class="crumbs title"><template v-for="(crumb, at) in crumbs" :key="at"><RouterLink class="crumb" :to="crumb.to">{{ crumb.label }}</RouterLink><span class="crumb-sep">/</span></template><span class="crumb-here">{{ title }}</span></h1>
        <span v-if="dirty && !form.locked" class="muted unsaved">{{ t('Unsaved changes') }}</span>
        <span v-if="state.saved && !dirty" class="saved-tick" role="status">✓ {{ t('Saved') }}</span>
      </div>
      <SmartButtons v-if="boxed.length && !device.phone && !missing" :buttons="boxed" />
      <div class="cp-right">
        <transition-group name="others" tag="span" class="faces others" :aria-label="t('Also here')"><FaceMark v-for="one in live.others" :id="one.id" :key="one.id" :name="one.name" model="res.users" :title="t('{0} has this record open', one.name)" /></transition-group>
        <template v-if="!device.phone">
          <span v-if="place >= 0 && around.length > 1" class="pager">
            <span class="pager-text">{{ formatNumber(place + 1) }} / {{ formatNumber(around.length) }}</span>
            <button class="btn icon" type="button" :disabled="form.busy" :aria-label="t('Previous record')" :title="t('Previous record')" @click="step(-1)">‹</button>
            <button class="btn icon" type="button" :disabled="form.busy" :aria-label="t('Next record')" :title="t('Next record')" @click="step(1)">›</button>
          </span>
          <button v-if="form.id && !missing && may.unlink" class="btn danger quiet" type="button" :disabled="form.busy" @click="remove">{{ t('Delete') }}</button>
          <PrintButton v-if="form.id && !missing" :id="form.id" :model="form.model" :documents="form.documents" :printers="form.printers" :disabled="!settled" />
          <GearMenu :parts="gear" />
        </template>
      </div>
    </div>
    <!-- On a phone a row of their own under the name; a window has no such line, there they stand at its top. -->
    <SmartButtons v-if="boxed.length && (device.phone || inWindow) && !missing" :buttons="boxed" row />
    <transition name="news"><div v-if="newer && !missing" class="newer" role="status"><span>{{ newer.who ? t('{0} saved this record just now.', newer.who) : t('This record was changed just now.') }}</span><button class="btn primary" type="button" :disabled="form.busy" @click="showNewer">{{ t('Show the new version') }}</button></div></transition>
    <transition name="news"><div v-if="clash && !missing" class="clash newer" role="alert">
      <div class="clash-top">
        <div>
          <div>{{ clash.by && clash.by.name ? t('{0} saved this record since it was shown here.', clash.by.name) : clash.message }}</div>
        </div>
        <span class="clash-actions">
          <button class="btn" type="button" :disabled="form.busy" @click="keepAllMine">{{ t('Keep mine for all') }}</button>
          <button class="btn" type="button" :disabled="form.busy" @click="takeAllTheirs">{{ t('Take theirs for all') }}</button>
        </span>
      </div>
      <div class="clash-fields">
        <div v-for="name in clashFields" :key="name" class="clash-field">
          <b>{{ screens.fields[name] ? screens.fields[name].label : name }}</b>
          <span class="clash-value"><span class="muted">{{ t('Theirs') }}</span><FieldValue :field="screens.fields[name]" :value="clash.theirs[name]" :record="clash.theirs" /></span>
          <span class="clash-value"><span class="muted">{{ t('Mine') }}</span><FieldValue :field="screens.fields[name]" :value="form.values[name]" :record="form.values" /></span>
          <span class="clash-actions">
            <button class="btn" type="button" :disabled="form.busy" @click="keepMine(name)">{{ t('Keep mine') }}</button>
            <button class="btn" type="button" :disabled="form.busy" @click="takeTheirs(name)">{{ t('Take theirs') }}</button>
          </span>
        </div>
      </div>
    </div></transition>
    <transition name="news"><div v-if="unsure && !missing" class="newer" role="alert"><span>{{ unsure.text }}</span><button v-if="!unsure.isSave" class="btn" type="button" @click="unsure = null">{{ t('I have seen it') }}</button></div></transition>
    <transition name="news"><div v-if="linkNote" class="from-link newer" role="alert"><span>{{ linkNote }}</span></div></transition>
    <transition name="news"><div v-if="accessNote && !missing" class="losing-access newer" role="alert"><span>{{ accessNote }}</span></div></transition>
    <DialogBox v-if="losing" question :title="t('Take away your own access?')" @close="losing = ''">
      <p>{{ losing }}</p>
      <template #foot><span class="grow" /><button class="btn quiet" type="button" @click="losing = ''">{{ t('Cancel') }}</button><button class="btn danger" type="button" @click="saveAnyway">{{ t('Save anyway') }}</button></template>
    </DialogBox>
    <div v-if="missing" class="empty"><p class="empty-title">{{ t('This record no longer exists.') }}</p></div>
    <!-- While it is saved and read again nothing can be typed or pressed in it: what was would be lost under what comes back. -->
    <div v-else-if="version" class="form-body" :class="{busy: form.busy}" :inert="form.busy">
      <component :is="ViewNode" :key="version" :node="arch" />
    </div>
    <div v-else class="empty">{{ t('Cooking...') }}</div>
    <div v-if="inWindow" class="window-foot" :inert="form.busy">
      <template v-if="foot.length"><component :is="ViewNode" v-for="(node, at) in foot.flatMap((one) => one.children)" :key="at" :node="node" /></template>
      <template v-else>
        <button v-if="!form.locked" class="btn primary" type="button" @click="keepAndClose">{{ t('Save') }}</button>
        <button class="btn" type="button" @click="discard">{{ t('Discard') }}</button>
      </template>
    </div>
  </div>
</template>
