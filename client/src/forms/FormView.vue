<script>
// One record, drawn from the model's form view. The form is always open for
// typing; Save and Discard appear once something changed. Above it, the breadcrumbs: the
// screens the person came through, each a way back.
import { computed, markRaw, onBeforeUnmount, onMounted, provide, reactive, ref, watch } from 'vue'
import { onBeforeRouteLeave, onBeforeRouteUpdate, useRoute, useRouter } from 'vue-router'

import { api, session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { changedValues, defaultsOf, missingFields, reactions, startingValues } from './editing.js'
import { registerUnsaved } from './leaving.js'
import { formOverflow } from './overflow.js'
import { device } from '../shared/device.js'
import { isMany, sameValue, toServer } from '../shared/format.js'
import { useLive } from '../server/live.js'
import { formatNumber } from '../server/moments.js'
import { pageIn } from '../chatter/sign-in.js'
import { print, printing } from '../documents/printing.js'
import { boundTo, runServerAction } from '../shared/actions.js'
import { attempt, flashSaved, forgetPictures, notify, rememberName, selfMayHaveChanged, showWarning, state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { depthOfTrail, listOf, openedFor, routeOf, startsWith, wayBack, withLink, withRecord } from '../shared/trail.js'
import { fieldNames, offered } from '../views/views.js'

const copy = (value) => JSON.parse(JSON.stringify(value))

export default {
  name: 'FormView',
  // action: the window action the record was opened in, or nothing for a record reached through a link
  props: { model: String, screens: Object, recordId: Number, action: Object, trail: Object, crumbs: Array },
  setup(props) {
    const route = useRoute()
    const router = useRouter()
    const model = props.model
    const fields = props.screens.fields
    const arch = props.screens.form
    const names = fieldNames(arch).filter((name) => fields[name])
    // A model whose records can be archived: the form reads `active` too, for its Archive button.
    const archivable = Boolean(fields.active) && fields.active.type === 'boolean'
    if (archivable && !names.includes('active')) {
      names.push('active')
    }
    const version = ref(0) // the form is drawn afresh after each load
    // What the action gives new records: {'default_kind': 'company'}, as in Odoo.
    const { n, ...query } = route.query // `n`: what this new record starts with (trail.js)
    const starts = Object.entries(startsWith({ n })).map(([key, value]) => [`default_${key}`, value])
    const defaults = { ...defaultsOf(props.action), ...Object.fromEntries(starts) }
    const missing = ref(false)
    let original = {}
    const newer = ref(null) // the record was saved since, by someone else or elsewhere while typing here: { who }
    // A save the server refused because somebody saved since: { message, by, theirs: { field: value } }.
    // The fields keep what was typed here until the person chooses theirs or mine for each.
    const clash = ref(null)
    const live = useLive(() => load(), {
      open: () => (form.id && !missing.value ? { model, id: form.id } : null),
      skip: () => form.busy, // its own save: read again in a moment
      news: (answers) => {
        // Of the record, only what the form shows; of its lines, anything.
        const differs = ({ action, answer, before, model: of }) => of !== model || action !== 'read' || !answer || !answer.records.length || names.some((name) => !sameValue(before.records[0][name], answer.records[0][name], fields[name]))
        const [record] = answers.filter((one) => one.model === model && one.answer && one.answer.records.length).map((one) => one.answer.records[0])
        const different = answers.filter(differs)
        if (!different.length) {
          return
        }
        const writer = record && record.write_uid
        const was = answers.find((one) => one.model === model && one.before && one.before.records.length)?.before.records[0].write_uid
        const another = Boolean(writer) && writer.id !== session.user?.uid && writer.id !== was?.id // saved by someone else as well
        // What the person did themselves (this save, a line, a button, another tab) is no news to them: it is simply shown.
        // While they are typing here that would throw it away: then saving or discarding reads the record again.
        if (different.every((one) => one.mine) && !another) {
          if (!dirty.value) {
            load(true)
          }
          return
        }
        newer.value = { who: writer && session.user && writer.id !== session.user.uid ? writer.name || '' : '' }
      },
    })
    let leaving = false
    const may = offered(arch, props.screens.may) // what the user may do with these records, and the form offers

    // What the fields and buttons inside the form work with.
    const form = reactive({
      model,
      fields,
      arch, // the view's tree: a <label for="..."> finds the attributes of the field it names there
      values: {},
      id: props.recordId,
      // Nothing can be typed into a record the user may not change, or a new one they may not make.
      locked: computed(() => (form.id ? !may.write : !may.create)),
      busy: true,
      touched: 0,
      lines: {}, // one2many field -> [{ key, id, values, original, removed }]
      lineFields: {}, // one2many field -> the fields of its lines
      waits: markRaw(new Set()), // what saving waits for: files on their way, asked by calling each
      tabs: (state.pages[route.path] = state.pages[route.path] || {}),
      setValue(name, value) {
        form.values[name] = value
        form.touched += 1
      },
      documents: props.screens.documents || [], // what the record can be printed as
      commit: (name) => onchange(name),
      // A press that is a whole change by itself (the next stage): the record is saved with it.
      settle: async (name) => {
        await onchange(name)
        return form.id ? await save() : true
      },
      press: (node) => press(node),
      openLink: (linked, id) => openLink(linked, id),
      ask: live.ask, // for what the form shows of other records, its lines: followed as the record is
    })
    provide('form', form)
    // The bug menu's view of this form: the fields and view it was given, and the record it holds.
    useDebugScreen({
      model,
      viewType: 'form',
      viewId: (props.screens.ids && props.screens.ids.form) || 0,
      actionId: props.action ? Number(props.action.id) || 0 : 0,
      fields,
      record: () => (form.id && version.value && !missing.value ? { ...form.values, id: form.id } : null),
    })

    const dirty = computed(() => {
      void form.touched
      if (names.some((name) => !isOne2many(name) && !sameValue(form.values[name], original[name], fields[name]))) {
        return true
      }
      return Object.keys(form.lines).some((name) => lineCommands(name).length > 0)
    })
    // What the record is called: its name, or else the first text the form shows of it.
    const title = computed(() => {
      const texts = ['name', 'display_name', ...names.filter((name) => fields[name].type === 'char')].map((name) => form.values[name])
      return texts.find((text) => typeof text === 'string' && text) || (form.id ? `#${form.id}` : t('New'))
    })

    function isOne2many(name) {
      return fields[name].type === 'one2many'
    }

    let shown = false // read once already: a later read is a re-read
    async function load(mine) { // `mine`: for what the person changed themselves
      form.busy = true
      newer.value = null
      clash.value = null
      live.begin()
      const typedBefore = !shown || dirty.value
      await attempt(async () => {
        let values
        if (form.id) {
          // A record that is gone and one the person may not read (another company's, say) are
          // answered alike, and shown alike: it is not there.
          const got = await live.ask(model, 'read', { ids: [form.id], fields: [...new Set([...names, ...(fields.write_uid ? ['write_uid'] : [])])] }).catch((problem) => (problem.status === 403 || problem.status === 404 ? { records: [] } : Promise.reject(problem)))
          if (got.records.length === 0) {
            missing.value = true
            return
          }
          if (dirty.value && !typedBefore) {
            // Typed into while it was read again (news of a save came as the person began): what they typed stays, and
            // they are told the record changed.
            newer.value = mine ? null : { who: '' }
            return
          }
          values = got.records[0]
          names.filter((name) => values[name] === undefined).forEach((name) => (values[name] = isMany(fields[name]) ? [] : null))
          original = copy(values)
        } else {
          const start = await startingValues(model, fields, names, defaults)
          values = start.values
          original = copy(start.own)
        }
        for (const key of Object.keys(form.values)) {
          delete form.values[key]
        }
        Object.assign(form.values, values)
        form.lines = {}
        form.touched = 0
        shown = true
        version.value += 1
        if (form.id) {
          rememberName(model, form.id, title.value) // what a breadcrumb leading back here says
        }
      })
      form.busy = false
    }

    // What changed in the lines of a one2many field, as the server takes it.
    function lineCommands(name) {
      const commands = []
      const lineFields = form.lineFields[name] || {}
      for (const line of form.lines[name] || []) {
        if (line.removed) {
          if (line.id) {
            commands.push([2, line.id])
          }
          continue
        }
        const changed = {}
        for (const [key, value] of Object.entries(line.values)) {
          const field = lineFields[key]
          if (!field || field.readonly || isMany(field) || key === 'id') {
            continue
          }
          if (!line.id || !sameValue(value, line.original[key], field)) {
            changed[key] = toServer(value, field)
          }
        }
        if (!line.id) {
          commands.push([0, 0, changed])
        } else if (Object.keys(changed).length) {
          commands.push([1, line.id, changed])
        }
      }
      return commands
    }

    function changes() {
      const lines = names.filter(isOne2many).map((name) => [name, lineCommands(name)])
      return { ...changedValues(form.values, original, fields, names), ...Object.fromEntries(lines.filter(([, commands]) => commands.length)) }
    }

    // One save at a time: a second press, or leaving while one is under way, waits for that one, so
    // that a new record is never made twice. `goingOn`: the person is on their way to another screen.
    let saving = null
    let goingOn = false
    function save(staying = true) {
      goingOn = goingOn || !staying
      saving =
        saving ||
        keep().finally(() => {
          saving = null
          goingOn = false
        })
      return saving
    }
    // Logging out, changing the password, the language or the companies replaces the form without
    // the router asking: these ask about its edits through the same question.
    onBeforeUnmount(registerUnsaved(() => dirty.value && !form.locked, () => save()))
    // A form of roles or access: what saving it would take from the person is said while they fill it in, and asked once more
    // when they save (the server refuses such a save until they say to save anyway).
    const accessNote = ref('')
    const losing = ref('') // what the server said when it refused the save
    let anyway = false
    let checking = 0
    watch(
      () => [form.touched, dirty.value],
      () => {
        clearTimeout(checking)
        if (!props.screens.guardsAccess || !dirty.value) {
          accessNote.value = ''
          return
        }
        checking = setTimeout(async () => {
          const got = await api.model(model, 'check_save', { ...(form.id ? { id: form.id } : {}), values: changes() }).catch(() => null)
          accessNote.value = (got && dirty.value && got.warning) || ''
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
    function showClash(problem) {
      const details = problem.details || {}
      clash.value = { message: problem.message, by: details.by || null, theirs: details.theirs || {} }
    }
    // Saves the values, or says the server wants the person asked first.
    async function send(values) {
      const asked = anyway ? { lose_own_access: true } : {}
      try {
        if (!form.id) {
          return await api.model(model, 'create', { values, context: { ...defaults, ...asked } })
        }
        if (Object.keys(values).length) {
          await api.model(model, 'write', { ids: [form.id], values, was: valuesAsShown(values, original, fields), ...(anyway ? { context: asked } : {}) })
        }
        return {}
      } catch (problem) {
        if (problem.kind === 'ChangedMeanwhile') {
          showClash(problem)
          return null
        }
        if (problem.kind !== 'LosesOwnAccess') {
          throw problem
        }
        losing.value = problem.message
        return null
      }
    }
    async function keep() {
      form.busy = true
      const arrived = await Promise.all([...form.waits].map((settled) => settled()))
      await reacting
      form.busy = false
      if (arrived.includes(false)) {
        notify(t('A file did not arrive: try it again, or take it off'))
        return false
      }
      const empty = missingFields(form.values, fields, names, arch)
      if (empty.length) {
        notify(t('Fill in: {0}', empty.map((name) => fields[name].label).join(', ')))
        return false
      }
      form.busy = true
      let saved = false
      let clashed = false
      await attempt(async () => {
        const made = await send(changes())
        if (!made) {
          clashed = clash.value !== null
          return
        }
        if (!form.id) {
          form.id = made.id
          if (!goingOn) {
            leaving = true
            await router.replace(routeOf(withRecord(props.trail, made.id), query))
          }
        } else {
          if (!goingOn) {
            await load()
          }
        }
        saved = true
        accessNote.value = ''
        forgetPictures(model)
        flashSaved()
        await selfMayHaveChanged(model)
      })
      form.busy = false
      // A clash keeps what was typed: it is not a refusal that puts a widget's value back.
      return clashed ? undefined : saved
    }

    async function discard() {
      if (!form.id) {
        leaving = true
        return back()
      }
      return load()
    }

    async function remove() {
      if (!(await sure(t('Delete this record? This cannot be undone.'), t('Delete'), true))) {
        return
      }
      const done = await attempt(async () => {
        await api.model(model, 'unlink', { ids: [form.id] })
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
      const done = await attempt(async () => {
        await api.model(model, 'write', { ids: [form.id], values, was: valuesAsShown(values, original, fields) })
        return true
      })
      if (done && hide) {
        leaving = true
        back()
      } else if (done) {
        await load()
      }
    }

    // A copy of the record, opened: what it has to differ in the model says itself ("Desk (copy)").
    async function duplicate() {
      const made = await attempt(() => api.model(model, 'copy', { ids: [form.id] }))
      if (made) {
        router.push(routeOf(withRecord(props.trail, made.ids[0]), query))
      }
    }
    const settled = computed(() => Boolean(form.id) && !missing.value && !dirty.value && !form.busy)
    const gear = computed(() => [
      ...(settled.value ? [printing(model, form.documents, [form.id], props.screens.printers)] : []),
      {
        items:
          !settled.value
            ? []
            : [...(may.create && props.action ? [{ label: t('Duplicate'), run: duplicate }] : []), ...(archivable && may.write ? [{ label: form.values.active === false ? t('Unarchive') : t('Archive'), run: archive }] : [])],
      },
      // The server actions offered for this model's forms: run on this record, then the form is read again.
      { items: !settled.value ? [] : boundTo(props.screens.actions, 'form').map((one) => ({ label: one.name, run: () => runServerAction(model, one.id, [form.id], { reload: load }) })) },
    ])

    // A button of the view: <button name="confirm" type="object"/> calls the model's method on this record.
    async function press(node) {
      if (node.attrs.confirm && !(await sure(node.attrs.confirm, node.attrs.string || t('Go on')))) {
        return
      }
      if ((dirty.value || !form.id) && !(await save())) {
        return
      }
      if (node.attrs.type === 'action') {
        await router.push(openedFor(props.trail, form.id, node.attrs.name, route.query))
        return
      }
      form.busy = true
      const told = await attempt(() => api.model(model, `call/${encodeURIComponent(node.attrs.name)}`, { ids: [form.id] }))
      if (told && pageIn(told.result)) {
        location.assign(pageIn(told.result))
        return
      }
      await load()
      if (told && typeof told.result === 'string' && told.result) {
        notify(told.result, 'ok', null, null, 6) // what the action has to say for itself
      }
    }

    // The model's own reactions to a change (its onchange methods): what they set is taken over,
    // then what they warned is shown.
    let reacting = null // the last of them, while it is under way: saving waits for what it sets
    function onchange(name) {
      const asked = version.value
      reacting = reactions(model, form.id, form.values, fields, names, name).then(({ values, warning }) => {
        if (version.value === asked) { // else the record was read again since: this is about what it was before
          Object.assign(form.values, values)
          showWarning(warning)
        }
      })
      return reacting
    }

    // One screen back along the trail: the list, or the record this one was reached from.
    const back = () => router.push(wayBack(props.trail, depthOfTrail(props.trail) - 1, route.query))
    // The records of the list this one was opened from: one before it and one after it, and from the last back to the first.
    const around = computed(() => (props.action && form.id && state.around.list === listOf(props.trail) ? state.around.ids : []))
    const place = computed(() => around.value.indexOf(form.id))
    const step = (by) => router.replace(routeOf(withRecord(props.trail, around.value[(place.value + by + around.value.length) % around.value.length]), query))
    const another = () => router.push(routeOf(withRecord(props.trail, 'new'), query))
    // On a phone the top row's secondary actions all live under one overflow: the pager, Delete, print and the gear.
    const overflow = computed(() =>
      formOverflow({
        steps: place.value >= 0 && around.value.length > 1 ? { text: `${formatNumber(place.value + 1)} / ${formatNumber(around.value.length)}`, previous: () => step(-1), next: () => step(1) } : null,
        remove: form.id && !missing.value && may.unlink ? { label: t('Delete'), run: remove } : null,
        print: form.documents.length === 1 && form.id && !missing.value ? { label: t('Print'), run: () => print(form.model, [form.id], form.documents[0].id), disabled: !settled.value } : null,
        gear: gear.value,
      }),
    )
    // One screen deeper: the record a link field points at. What was typed here is saved
    // first, as in Odoo, so that nothing is lost and the way back finds the record as left.
    async function openLink(linked, id) {
      if ((dirty.value || !form.id) && !(await save())) {
        return
      }
      const from = props.trail.record === 'new' ? withRecord(props.trail, form.id) : props.trail
      await router.push(routeOf(withLink(from, linked, id), route.query))
    }
    // Leaving a record with changes saves them, as Odoo does. What cannot be saved (a field
    // still empty, a refusal) keeps the person on it, told why; Discard is how changes are dropped.
    const guard = async () => leaving || !dirty.value || form.locked || (await save(false))
    onBeforeRouteLeave(guard)
    onBeforeRouteUpdate(guard)
    // A new record asked for by its address, by someone who may not make one: back to the list.
    onMounted(() => (!form.id && !may.create ? back() : load()))

    // Puts the newer version in place of this one. What was typed here goes with it, so that is asked first.
    const showNewer = async () => {
      if (!dirty.value || (await sure(t('What you typed here and did not save is lost.'), t('Show the new version'), true))) {
        await load()
      }
    }

    return { live: live.state, newer, showNewer, accessNote, losing, saveAnyway, clash, clashFields, keepMine, takeTheirs, keepAllMine, takeAllTheirs, arch, form, version, missing, dirty, title, may, state, gear, overflow, device, settled, print, save, discard, remove, back, another, around, place, step, formatNumber }
  },
}
</script>

<template>
<div class="form-page">
  <div class="cp">
    <div class="cp-left">
    <!-- Save and Discard stand where New stands, before the breadcrumbs: a button never moves with the length of a name. -->
    <template v-if="(dirty || !form.id) && !form.locked">
      <button class="btn primary" :disabled="form.busy" @click="save()">{{ t('Save') }}</button>
      <button class="btn" :disabled="form.busy" @click="discard">{{ t('Discard') }}</button>
    </template>
    <button v-else-if="form.id && may.create && action" class="btn primary" :disabled="form.busy" @click="another">{{ t('New') }}</button>
    <h1 class="title crumbs"><template v-for="(crumb, at) in crumbs" :key="at"><router-link class="crumb" :to="crumb.to">{{ crumb.label }}</router-link><span class="crumb-sep">/</span></template><span class="crumb-here">{{ title }}</span></h1>
    <span v-if="dirty && !form.locked" class="muted unsaved">{{ t('Unsaved changes') }}</span>
    <span v-if="state.saved && !dirty" class="saved-tick" role="status">✓ {{ t('Saved') }}</span>
    </div>
    <div class="cp-right">
    <transition-group name="others" tag="span" class="faces others" :aria-label="t('Also here')"><face-mark v-for="one in live.others" :key="one.id" :name="one.name" model="res.users" :id="one.id" :title="t('{0} has this record open', one.name)"></face-mark></transition-group>
    <template v-if="!device.phone">
    <span v-if="place >= 0 && around.length > 1" class="pager">
      <span class="pager-text">{{ formatNumber(place + 1) }} / {{ formatNumber(around.length) }}</span>
      <button class="btn icon" :disabled="form.busy" @click="step(-1)" :aria-label="t('Previous record')" :title="t('Previous record')">‹</button>
      <button class="btn icon" :disabled="form.busy" @click="step(1)" :aria-label="t('Next record')" :title="t('Next record')">›</button>
    </span>
    <button v-if="form.id && !missing && may.unlink" class="btn danger quiet" :disabled="form.busy" @click="remove">{{ t('Delete') }}</button>
    <button v-if="form.documents.length === 1 && form.id && !missing" class="btn icon print-record" type="button" :disabled="!settled" :title="t('Print')" :aria-label="t('Print')" @click="print(form.model, [form.id], form.documents[0].id)"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M4.500 6V2h7v4M4.500 11.500h-2V6.500h11v5h-2M4.500 9.500h7V14h-7z"/></svg></button>
    <gear-menu :parts="gear"></gear-menu>
    </template>
    <gear-menu v-else class="form-overflow" :parts="overflow" more></gear-menu>
    </div>
  </div>
  <transition name="news"><div v-if="newer && !missing" class="newer" role="status"><span>{{ newer.who ? t('{0} saved this record just now.', newer.who) : t('This record was changed just now.') }}</span><button class="btn primary" type="button" :disabled="form.busy" @click="showNewer">{{ t('Show the new version') }}</button></div></transition>
  <transition name="news"><div v-if="clash && !missing" class="newer clash" role="alert">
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
        <span class="clash-value"><span class="muted">{{ t('Theirs') }}</span><field-value :field="screens.fields[name]" :value="clash.theirs[name]"></field-value></span>
        <span class="clash-value"><span class="muted">{{ t('Mine') }}</span><field-value :field="screens.fields[name]" :value="form.values[name]"></field-value></span>
        <span class="clash-actions">
          <button class="btn" type="button" :disabled="form.busy" @click="keepMine(name)">{{ t('Keep mine') }}</button>
          <button class="btn" type="button" :disabled="form.busy" @click="takeTheirs(name)">{{ t('Take theirs') }}</button>
        </span>
      </div>
    </div>
  </div></transition>
  <transition name="news"><div v-if="accessNote && !missing" class="newer losing-access" role="alert"><span>{{ accessNote }}</span></div></transition>
  <dialog-box v-if="losing" :title="t('Take away your own access?')" @close="losing = ''">
    <p>{{ losing }}</p>
    <template #foot><span class="grow"></span><button class="btn quiet" type="button" @click="losing = ''">{{ t('Cancel') }}</button><button class="btn danger" type="button" @click="saveAnyway">{{ t('Save anyway') }}</button></template>
  </dialog-box>
  <div v-if="missing" class="empty"><p class="empty-title">{{ t('This record no longer exists.') }}</p></div>
  <!-- While it is saved and read again nothing can be typed or pressed in it: what was would be lost under what comes back. -->
  <div v-else-if="version" class="form-body" :class="{ busy: form.busy }" :inert="form.busy">
    <form-node :key="version" :node="arch"></form-node>
  </div>
  <div v-else class="empty">{{ t('Cooking...') }}</div>
</div>
</template>
