<script>
// Chooses what goes into a file: fields from the left, going deeper through links, into the list on
// the right, in the order the columns will have. It starts with the columns of the list one came from.
import { computed, onMounted, reactive, ref, watch } from 'vue'

import { api } from '../server/api.js'
import { exportable, fieldsOf, saveFile } from '../shared/exchange.js'
import { EXPORT_AS_JOB, lookAtJobs } from '../jobs/jobs.js'
import { formatNumber } from '../server/moments.js'
import { oneAtATime } from '../shared/one-at-a-time.js'
import { attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'ExportDialog',
  components: { DialogBox },
  directives: { focus },
  // name: what the records are called, for the job a big export becomes
  props: { model: String, name: String, what: Object, count: Number, start: Array },
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const tree = reactive([]) // [{ path, label, full, model, deep, open, busy }], as it stands on screen
    const chosen = reactive([]) // [{ path, label }]
    const typed = ref('')
    const busy = ref(false)
    const how = reactive({ format: 'xlsx', compatible: false })
    const lines = (fields, above) => exportable(fields).map((field) => ({ path: (above ? `${above.path}/` : '') + field.name, label: field.label, full: (above ? `${above.full} / ` : '') + field.label, model: field.model, deep: above ? above.deep + 1 : 0, open: false }))
    const idLine = (above, name, label) => ({ path: `${above ? `${above.path}/` : ''}${name}`, label, full: `${above ? `${above.full} / ` : ''}${label}`, model: '', deep: above ? above.deep + 1 : 0, open: false })
    const ids = (above) => [idLine(above, 'id', t('External ID')), idLine(above, '.id', t('ID'))]
    onMounted(() =>
      attempt(async () => {
        tree.push(...ids(null), ...lines(await fieldsOf(props.model), null))
        chosen.push(...props.start.map((name) => tree.find((line) => line.path === name)).filter(Boolean).map(({ path, full }) => ({ path, label: full })))
      }),
    )
    // A press while the fields are still coming is ignored: the line is open and busy before the
    // wait, so its fields go in once and the twistie and the tree stay in step.
    const toggle = (line) =>
      attempt(async () => {
        if (line.busy) {
          return
        }
        const at = tree.indexOf(line)
        if (line.open) {
          let end = at + 1
          while (end < tree.length && tree[end].deep > line.deep) {
            end += 1
          }
          tree.splice(at + 1, end - at - 1)
          line.open = false
        } else {
          line.busy = true
          line.open = true
          try {
            tree.splice(at + 1, 0, ...ids(line), ...lines(await fieldsOf(line.model), line))
          } catch (problem) {
            line.open = false
            throw problem
          } finally {
            line.busy = false
          }
        }
      })
    const shown = computed(() => {
      const said = typed.value.trim().toLowerCase()
      return said ? tree.filter((line) => line.full.toLowerCase().includes(said)) : tree
    })
    const isOn = (line) => chosen.some((one) => one.path === line.path)
    const drop = (path) => chosen.splice(chosen.findIndex((one) => one.path === path), 1)
    const pick = (line) => (isOn(line) ? drop(line.path) : chosen.push({ path: line.path, label: line.full }))
    // A file to be imported again has to say which record each line is, or every line becomes a new one.
    watch(
      () => how.compatible,
      (on) => {
        if (on && !chosen.some((one) => one.path === 'id' || one.path === '.id')) {
          chosen.unshift({ path: '.id', label: t('ID') })
        }
      },
    )
    const move = (at, by) => chosen.splice(at + by, 0, ...chosen.splice(at, 1))
    // Dragged to another place in the list: it moves while it is over the others.
    const held = ref(-1)
    const over = (at) => {
      if (held.value >= 0 && held.value !== at) {
        move(held.value, at - held.value)
        held.value = at
      }
    }
    // Many records are written in the background: the file waits in the job, which the top bar shows, and the screen
    // stays free meanwhile. How many there are is counted only as far as that needs.
    const isBig = async () => {
      if (props.count !== null) {
        return props.count > EXPORT_AS_JOB
      }
      // asked once: the count only decides where the export runs, at the moment it is asked for
      const { count } = await api.model(props.model, 'count', { domain: props.what.domain, limit: EXPORT_AS_JOB + 1 })
      return count > EXPORT_AS_JOB
    }
    // One export at a time: a second press while the first is still being asked for is ignored.
    const save = oneAtATime(async () => {
      const body = { ...props.what, ...how, fields: chosen.map((one) => one.path) }
      const got = await attempt(async () => ((await isBig()) ? { later: await api.model(props.model, 'export', { ...body, later: t('Export of {0}', props.name || props.model) }) } : api.model(props.model, 'export', body)))
      if (got && got.later) {
        notify(t('The export goes on in the background. The top bar says when the file is ready.'), 'ok')
        lookAtJobs()
        emit('close')
      } else if (got) {
        saveFile(got)
        notify(t('{0} lines written to {1}', formatNumber(got.rows), got.name), 'ok')
        emit('close')
      }
    }, busy)
    const said = computed(() => (props.count === null ? t('Every record found') : t('{0} record(s)', formatNumber(props.count))))
    return { chosen, typed, busy, how, toggle, shown, isOn, drop, pick, move, held, over, save, said, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Export')" wide :busy="busy" @close="$emit('close')">
    <p class="dialog-lead"><b>{{ said }}</b> · {{ t('tick what the file is to hold, and put its columns in order') }}</p>
    <div class="export-sides">
      <div class="export-side">
        <input v-model="typed" v-focus class="f-input" type="search" :placeholder="t('Search...')" :aria-label="t('Search...')">
        <div class="export-scroll">
          <div v-for="line in shown" :key="line.path" class="export-line" :style="{'--deep': typed ? 0 : line.deep}">
            <button v-if="line.model && !typed && line.deep < 6" class="pivot-open" type="button" :aria-expanded="line.open" :aria-label="line.label" @click="toggle(line)">{{ line.open ? '−' : '+' }}</button><span v-else class="none pivot-open" />
            <label><input type="checkbox" :checked="isOn(line)" @change="pick(line)"> {{ typed ? line.full : line.label }}</label>
          </div>
        </div>
      </div>
      <div class="export-side">
        <div class="sp-title">{{ t('Columns of the file') }} ({{ chosen.length }})</div>
        <transition-group tag="div" name="sorted" class="export-scroll">
          <div v-for="(one, at) in chosen" :key="one.path" class="export-chosen" :class="{held: held === at}" draggable="true" @dragstart="held = at" @dragend="held = -1" @dragover.prevent="over(at)">
            <span class="export-grip" aria-hidden="true">⠿</span><span class="export-name">{{ one.label }}</span>
            <button class="tag-x" type="button" :disabled="at === 0" :aria-label="t('Up')" @click="move(at, -1)">↑</button>
            <button class="tag-x" type="button" :disabled="at === chosen.length - 1" :aria-label="t('Down')" @click="move(at, 1)">↓</button>
            <button class="tag-x" type="button" :aria-label="t('Remove')" @click="drop(one.path)">×</button>
          </div>
        </transition-group>
      </div>
    </div>
    <template #foot>
      <span class="kinds" role="radiogroup" :aria-label="t('File')"><button v-for="[format, label] in [['xlsx', 'Excel'], ['csv', 'CSV']]" :key="format" class="kind word" :class="{on: how.format === format}" type="button" role="radio" :aria-checked="how.format === format" @click="how.format = format">{{ label }}</button></span>
      <label class="export-again" :title="t('The columns are headed with the fields\' own names, so that the file can be changed and imported again.')"><input v-model="how.compatible" type="checkbox"> {{ t('to be imported again') }}</label>
      <span class="grow" />
      <button class="btn quiet" type="button" :disabled="busy" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button class="btn primary" type="button" :disabled="busy || !chosen.length" @click="save">{{ busy ? t('Writing...') : t('Export') }}</button>
    </template>
  </DialogBox>
</template>
