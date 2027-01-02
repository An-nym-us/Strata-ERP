// Changing a screen's XML while it is on the screen: what is typed is tried by the server, the screen beside it is drawn with
// it for this person alone, and once saved for everybody. What is written are changes to the view the apps brought, never that
// view itself, so taking them back leaves what the apps have. Who may, and what is wrong, the server says.
import { reactive } from 'vue'

import { api } from '../server/api.js'
import { leaveWithChanges, settleUnsaved, unsavedOnScreen } from '../forms/leaving.js'
import { offerUndo, state as shared, sure, tryView, viewsChanged } from '../shared/store.js'
import { t } from '../shared/texts.js'

const PAUSE = 450 // milliseconds without a key before what is typed is tried

const plainLines = (text) => (text || '').replace(/\r\n?/gu, '\n')

const nothingYet = () => ({
  loading: true,
  refused: false, // the server does not let this person change views
  problem: '', // what went wrong with asking, not with the text
  id: 0,
  name: '',
  type: '',
  version: 0, // of the changes that are kept: a save says which one it was written on
  kept: '', // the changes everybody sees
  text: '', // those being written
  whole: '', // the screen with the last text that fits, its elements marked by who wrote them (view-marks.js)
  shipped: '', // the same as the apps have it
  views: {}, // id -> { name, app }
  history: [],
  faults: [], // [{ line, column, why }]
  trying: false,
  saving: false,
  waits: false, // the preview waits: drawing the screen anew would lose what is typed in it
  meanwhile: null, // { who, when }: somebody saved changes of theirs since this text was begun
})

// `screen`: { model, view_type, view_id }.
export function useViewEditing(screen, pause = PAUSE) {
  const state = reactive(nothingYet())
  let turn = 0
  let timer = null
  let fits = null // the screen's XML with the text as it is now, once the server has said it fits

  const isDirty = () => state.text !== state.kept

  // What the server says of the screen: `keepText`: what is being written stays.
  const take = (got, keepText = false) => {
    Object.assign(state, { id: got.id || 0, name: got.name || '', type: got.type, version: got.version, kept: plainLines(got.arch), shipped: got.shipped, views: got.views, history: got.history })
    if (!keepText) {
      Object.assign(state, { text: state.kept, whole: got.whole, faults: got.faults, meanwhile: null })
    }
  }

  // This client cannot draw it, though the server could read it: it is not saved.
  const notDrawn = () => {
    fits = null
    state.faults = [{ line: 1, column: 0, why: t('The screen cannot be drawn with these changes.') }]
    tryView(null)
  }

  // Draws the screen with the text that fits, or as it is where that is what everybody has.
  const show = () => {
    state.waits = false
    if (fits === null || !isDirty()) {
      tryView(null)
      return
    }
    if (unsavedOnScreen()) {
      state.waits = true
      return
    }
    try {
      tryView({ model: screen.model, type: state.type, id: state.id, arch: fits })
    } catch {
      notDrawn()
    }
  }
  // The person says that what is typed in the screen may go, or be saved, first.
  const showAnyway = async () => {
    if (await leaveWithChanges(true)) {
      show()
    }
  }

  const attemptText = async (mine, text) => {
    const got = await api.tryScreenXml(screen, text)
    if (mine !== turn) {
      return
    }
    state.faults = got.faults
    fits = got.faults.length ? null : got.arch
    if (fits !== null) {
      state.whole = got.whole
      show()
    }
  }
  // Asks whether the text fits, for the last one typed alone.
  const tryText = async () => {
    clearTimeout(timer)
    turn += 1
    const mine = turn
    state.trying = true
    try {
      await attemptText(mine, state.text)
      Object.assign(state, mine === turn ? { problem: '' } : {})
    } catch (failure) {
      Object.assign(state, mine === turn ? { problem: failure.message } : {})
    } finally {
      Object.assign(state, mine === turn ? { trying: false } : {})
    }
  }

  const write = (text) => {
    if (text === state.text) {
      return
    }
    Object.assign(state, { text, trying: true }) // what is said of the text before says nothing of this one
    fits = null
    turn += 1 // nor does an answer that is still to come
    clearTimeout(timer)
    timer = setTimeout(tryText, pause)
  }

  const load = async () => {
    Object.assign(state, nothingYet())
    try {
      take(await api.screenXml(screen))
    } catch (failure) {
      const refused = [403, 404].includes(failure.status)
      Object.assign(state, { refused, problem: refused ? '' : failure.message })
    } finally {
      Object.assign(state, { loading: false })
    }
  }

  // Why a text was not saved. One that somebody else was faster with stays, beside what they made of the screen.
  const refusedSave = async (failure) => {
    if (failure.status === 422 && failure.details && failure.details.faults) {
      state.faults = failure.details.faults
      return
    }
    if (failure.status !== 409 || failure.kind !== 'ChangedMeanwhile') {
      state.problem = failure.message
      return
    }
    take(await api.screenXml(screen), true)
    state.meanwhile = { who: (failure.details && failure.details.who && failure.details.who.name) || '', when: (failure.details && failure.details.when) || '' }
    viewsChanged()
    await tryText()
  }

  // Keeps `text` as the changes to the screen, for everybody. Gives whether that was done.
  const keep = async (text, said) => {
    const before = state.kept
    clearTimeout(timer)
    turn += 1
    Object.assign(state, { saving: true, trying: false, problem: '' })
    try {
      take(await api.saveScreenXml(screen, text, state.version))
      fits = null
      Object.assign(state, { waits: false })
      viewsChanged()
      offerUndo(said, () => keep(before, t('It is as it was before.')))
      return true
    } catch (failure) {
      await refusedSave(failure).catch((other) => (state.problem = other.message))
      return false
    } finally {
      Object.assign(state, { saving: false })
    }
  }
  const save = async () => {
    if (state.saving) {
      return false
    }
    if (!isDirty()) {
      return true
    }
    if (unsavedOnScreen() && !(await leaveWithChanges(true))) {
      return false
    }
    return keep(state.text, t('Saved: everybody has the screen like this now.'))
  }
  const takeBack = async () => {
    if ((await sure(t('Take back all changes to this screen? Everybody gets it as the apps have it. They stay in its history.'), t('Take back'), true)) && (await leaveWithChanges(true))) {
      await keep('', t('The screen is as the apps have it.'))
    }
  }
  // Ends the editing: what is written and not saved is asked about first. Gives whether to go on.
  const end = async () => {
    if (isDirty() && !(await settleUnsaved(save))) {
      return false
    }
    turn += 1
    clearTimeout(timer)
    if (shared.trial && unsavedOnScreen() && !(await leaveWithChanges(true))) {
      return false
    }
    tryView(null)
    return true
  }
  // The changes somebody else saved meanwhile, in place of one's own text.
  const takeTheirs = () => {
    state.meanwhile = null
    write(state.kept)
    return tryText()
  }
  // Whether a click saves: something is written, and nothing is known to be wrong with it.
  const canSave = () => isDirty() && !state.faults.length && !state.saving

  return { state, isDirty, canSave, load, write, tryText, showAnyway, notDrawn, save, takeBack, takeTheirs, end }
}
