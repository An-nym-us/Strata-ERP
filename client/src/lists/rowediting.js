// A list whose view says editable="bottom" (or "top") is typed in where it stands, as in Odoo: a
// press on a row opens it, going on to another row or off the list saves it, Escape drops what was typed.
import { computed, onBeforeUnmount, provide, reactive, ref } from 'vue'
import { onBeforeRouteLeave, onBeforeRouteUpdate } from 'vue-router'

import { api } from '../server/api.js'
import { troubledIn } from '../forms/date-troubles.js'
import { changedValues, keptAnswers, missingFields, reactions, startingValues } from '../forms/editing.js'
import { registerUnsaved } from '../forms/leaving.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { attempt, flashSaved, notify, selfMayHaveChanged, showWarning } from '../shared/store.js'
import { t } from '../shared/texts.js'

const copy = (value) => JSON.parse(JSON.stringify(value))

// `records` gives the list's records in the order they stand in, with undefined where some were not read yet; `defaults` what its action gives new ones;
// `added`, where given, is called with a record just made; what `whenSaved` is given, after every save. `names`: the fields a row
// saves; `read`: those it is read with, where more is needed to show it (the currency of an amount).
export function rowEditing({ model, fields, names, read = names, arch, defaults, records, added }) {
  // The row being typed in: { record (null for a new one), id, values, original, begun: the values it opened with, chosen: the fields given a value since, at: the column pressed }.
  const row = ref(null)
  let reacting = null // the model's answer to the last change, while it is under way
  let saving = null
  let saved = null // whenSaved()

  const open = (record, values, original, at) => {
    row.value = reactive({ record, id: record ? record.id : 0, values: copy(values), original: copy(original), begun: copy(values), chosen: new Set(), at, busy: false })
  }
  const changes = () => changedValues(row.value.values, row.value.original, fields, names, row.value.id ? undefined : row.value.chosen)
  // Something was typed into the open row.
  const dirty = () => Boolean(row.value) && Object.keys(changedValues(row.value.values, row.value.begun, fields, names)).length > 0

  async function keep() {
    await reacting
    const now = row.value
    if (!now) {
      return true // it was put back with Escape meanwhile
    }
    const values = changes()
    if (!dirty()) {
      row.value = null // nothing was typed: a new row goes again
      return true
    }
    const missing = missingFields(now.values, fields, names, arch)
    if (missing.length) {
      notify(t('Fill in: {0}', missing.map((name) => fields[name].label).join(', ')))
      return false
    }
    const troubled = troubledIn(arch, fields, now.values, now.id ? now.original : {})
    if (troubled) {
      notify(troubled.words)
      return false
    }
    now.busy = true
    let clashed = false
    const done = await attempt(async () => {
      if (now.id) {
        try {
          await api.model(model, 'write', { ids: [now.id], values, was: valuesAsShown(values, now.original, fields) })
        } catch (problem) {
          if (problem.kind !== 'ChangedMeanwhile') {
            throw problem
          }
          clashed = true
          throw problem
        }
      } else {
        const { id } = await api.model(model, 'create', { values, context: defaults })
        Object.assign(now, { id })
      }
      // asked once: what the person just saved, as the server has it now
      const [fresh] = (await api.model(model, 'read', { ids: [now.id], fields: read })).records
      if (now.record) {
        Object.assign(now.record, fresh || {})
      } else if (fresh && added) {
        added(fresh)
      }
      await selfMayHaveChanged(model)
      return true
    })
    Object.assign(now, { busy: false })
    if (clashed) {
      // The row goes back as it was; its record is read again so the list shows what was saved there.
      if (row.value === now) {
        row.value = null
      }
      // asked once: what the server has of this record now, after the refusal
      const [fresh] = (await api.model(model, 'read', { ids: [now.id], fields: read }).catch(() => ({ records: [] }))).records
      if (fresh && now.record) {
        Object.assign(now.record, fresh)
      }
      return false
    }
    if (done) {
      if (row.value === now) {
        row.value = null // put back with Escape while it was saved, another row may be open by now
      }
      flashSaved()
      saved?.()
    }
    return Boolean(done)
  }
  // Saves the row being typed in, if any; false when it cannot be saved, and then it stays open.
  // One save at a time: whoever asks while one is under way waits for that one.
  function leave() {
    if (!row.value) {
      return Promise.resolve(true)
    }
    saving ||= keep().finally(() => (saving = null))
    return saving
  }
  const discard = () => (row.value = null)

  async function edit(record, at = 0) {
    if ((row.value && row.value.id === record.id) || !(await leave())) {
      return
    }
    open(record, record, record, at)
  }
  async function add() {
    if (!(await leave())) {
      return
    }
    await attempt(async () => {
      const start = await startingValues(model, fields, read, defaults, { saved: names })
      open(null, start.values, start.own, 0)
      showWarning(start.warning)
    })
  }
  // Enter: this row is saved and the next one opened; after a new one, another new one.
  async function next(at) {
    const { id } = row.value
    const now = records()
    const after = id ? now[now.findIndex((record) => record && record.id === id) + 1] : null
    if (!(await leave())) {
      return undefined
    }
    return id ? after && edit(after, at) : add()
  }
  function set(name, value) {
    row.value.values[name] = value
    row.value.chosen.add(name)
  }
  function react(name) {
    const now = row.value
    reacting =
      now &&
      reactions(model, now.id, now.values, fields, read, name).then(({ values, warning }) => {
        const kept = keptAnswers(values, names, fields)
        Object.assign(now.values, kept)
        Object.keys(kept).forEach((key) => now.chosen.add(key))
        showWarning(warning)
      })
    return reacting
  }

  return { whenSaved: (run) => (saved = run), row, edit, add, next, leave, discard, set, react, dirty }
}

// The form the fields of the open row work on, provided to them by what draws the row: a line of the table (RowEditor.vue)
// or a phone's sheet (RowSheet.vue), with their props { editing, fields, model }. Gives the row, and which columns are
// only drawn and never typed in.
export function rowForm({ editing, fields, model }) {
  const { row, set, react } = editing
  const now = row.value
  provide(
    'form',
    reactive({
      model,
      fields,
      values: now.values,
      id: now.id,
      locked: computed(() => now.busy),
      inLine: true,
      lines: {},
      lineFields: {},
      tabs: {},
      setValue: set,
      commit: react,
      settle: react,
      press() {},
    }),
  )
  return { now, drawnOnly: (column) => column.field.readonly || column.field.type === 'one2many' }
}

// The same for a screen: leaving it, or a press anywhere off the list, saves the row. (A press on
// another row opens that one, which saves this one first.)
export function useRowEditing(list) {
  const editing = rowEditing(list)
  const away = (event) => editing.row.value && !event.target.closest('.sheet-table, .row-acts, .dialog-ground, .message') && editing.leave()
  window.addEventListener('pointerdown', away, true)
  onBeforeUnmount(() => window.removeEventListener('pointerdown', away, true))
  onBeforeRouteLeave(editing.leave)
  onBeforeRouteUpdate(editing.leave)
  onBeforeUnmount(registerUnsaved(editing.dirty, editing.leave))
  return editing
}
