<script>
// Brings the rows of a file in as records: choose the file, say which column is for which field
// (most are found by what stands above them), try it without saving anything, then save. Lines that
// cannot be saved are named, and come back as a file to put right.
import { computed, reactive, ref } from 'vue'

import { api } from '../server/api.js'
import { MOST_BYTES, badLines, bytesOf, fieldsOf, importable, matched, rootOf, samplesOf, saveFile, usedOf, waysOf } from '../shared/exchange.js'
import { AS_JOB, useFollowing } from '../jobs/jobs.js'
import { formatNumber, usualWays } from '../server/moments.js'
import { staggerOf } from '../shared/motion.js'
import { attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import CountUp from '../shared/CountUp.vue'
import DialogBox from '../shared/DialogBox.vue'
import FieldMenu from '../charts/FieldMenu.vue'
import JobWatch from '../jobs/JobWatch.vue'

export default {
  name: 'ImportDialog',
  components: { CountUp, DialogBox, FieldMenu, JobWatch },
  props: { model: String, name: String },
  emits: ['close', 'saved', 'show'],

  setup(props, { emit, expose }) {
    expose({})
    const options = ref([])
    const file = reactive({ name: '', data: '', sheets: [], sheet: '', separator: null })
    const all = ref([]) // every row of the file
    const headed = ref(true) // the first row says what the columns are
    const names = ref([]) // the field each column is for, '' for a column left out
    const ways = reactive({ dates: 'iso', decimal: '.', tracking: false })
    const own = reactive({}) // the ways the person chose: not worked out again for this file
    const busy = ref('')
    const over = ref(false)
    const result = ref(null) // what the last try or save answered
    const rows = computed(() => (headed.value ? all.value.slice(1) : all.value))
    const wide = computed(() => all.value.reduce((most, row) => Math.max(most, row.length), 0))
    const heads = computed(() => Array.from({ length: wide.value }, (_, at) => (headed.value && all.value[0] && all.value[0][at]) || t('Column {0}', at + 1)))
    const columns = computed(() => heads.value.map((head, at) => ({ at, head, says: samplesOf(rows.value, at) })))
    const used = computed(() => names.value.filter(Boolean).length)

    // The fields a column can go into; a file that is read sooner waits for them.
    const asked = attempt(async () => {
      const fields = await fieldsOf(props.model)
      const lists = [...new Set(fields.filter((field) => field.type === 'one2many' && !field.readonly).map((field) => field.model))]
      const read = new Map(await Promise.all(lists.map(async (model) => [model, await fieldsOf(model).catch(() => [])])))
      options.value = importable(fields, (model) => read.get(model) || [])
    })
    const settle = () => {
      result.value = null
      Object.assign(ways, waysOf(rows.value, names.value, options.value, usualWays()), own)
    }
    const match = () => {
      names.value = matched(heads.value, options.value)
      settle()
    }
    let latest = 0 // the last piece of work asked for: only it sets busy off, and only a read that is still the last shows its answer
    const work = async (what, body) => {
      latest += 1
      const mine = latest
      busy.value = what
      await attempt(() => body(mine))
      if (mine === latest) {
        busy.value = ''
      }
    }
    const read = (more = {}) =>
      work('read', async (mine) => {
        const [got] = await Promise.all([api.sheets('read', { data: file.data, ...more }), asked])
        if (mine !== latest) {
          return
        }
        Object.assign(file, { sheets: got.sheets, sheet: got.sheet, separator: got.separator })
        all.value = got.rows
        match()
      })
    const again = () => {
      Object.assign(file, { name: '', data: '', sheets: [], sheet: '', separator: null })
      all.value = []
      result.value = null
      delete own.dates
      delete own.decimal
    }
    const take = async (chosen) => {
      over.value = false
      if (!chosen) {
        return
      }
      if (chosen.size > MOST_BYTES) {
        notify(t('A file of up to 20 MB can be imported; split this one into several.'))
        return
      }
      const data = await attempt(() => bytesOf(chosen))
      if (data !== undefined) {
        again()
        Object.assign(file, { name: chosen.name, data })
        await read()
      }
    }
    const choose = (at, name) => {
      names.value = names.value.map((one, place) => (place === at ? name : one && rootOf(one) === rootOf(name) ? '' : one))
      settle()
    }
    const labelOf = (name) => (options.value.find((one) => one.name === name) || { label: t('Not imported') }).label

    // A long file is worked on in the background: the window follows it, and may be closed.
    const job = ref(null)
    const follow = useFollowing()
    const inBackground = async (body, part) => {
      const { job: id } = await api.model(props.model, 'import', { ...body, heads: part.columns.map((at) => heads.value[at]), later: body.mode === 'test' ? t('Trying an import into {0}', props.name) : t('Import into {0}', props.name) })
      const ended = await follow(id, (now) => (job.value = now))
      job.value = null
      if (ended && ended.progress.state === 'failed') {
        throw new Error(ended.problem)
      }
      return ended && ended.result // none: it was stopped, or the window was closed
    }
    const run = (mode) =>
      work(mode, async () => {
        const part = usedOf(rows.value, names.value)
        const body = { fields: part.fields, rows: part.rows, mode, ...ways }
        const got = part.rows.length > AS_JOB ? await inBackground(body, part) : await api.model(props.model, 'import', body)
        if (!got) {
          return
        }
        result.value = { ...got, mode, problems: got.problems.map((one) => ({ ...one, column: one.column === null ? null : part.columns[one.column] })) }
        if (got.saved) {
          emit('saved')
        }
      })
    const lineOf = (row) => row + (headed.value ? 2 : 1) // as the spreadsheet counts them
    const wrong = computed(() => (result.value ? result.value.problems.filter((one) => !one.warning) : []))
    const warned = computed(() => (result.value ? result.value.problems.filter((one) => one.warning) : []))
    const good = computed(() => (result.value ? result.value.created + result.value.updated : 0))
    const badFile = () =>
      attempt(async () => {
        const name = `${file.name.replace(/\.\w+$/u, '')} - ${t('lines to put right')}`
        saveFile(await api.sheets('write', { name, format: 'xlsx', rows: badLines(heads.value, rows.value, result.value.failed, result.value.problems) }))
      })
    const separators = [[',', t('Comma')], [';', t('Semicolon')], ['\t', t('Tab')], ['|', t('Bar')]]
    const whole = (saved) => formatNumber(Math.round(saved))
    return { whole, options, job, file, rows, headed, ways, own, busy, over, result, columns, names, used, match, read, take, choose, labelOf, run, lineOf, wrong, warned, good, badFile, again, separators, formatNumber, staggerOf, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Import into {0}', name)" wide :busy="Boolean(busy) && !job" @close="$emit('close')">
    <label v-if="!rows.length && !busy" class="drop-place" :class="{over}" @dragover.prevent="over = true" @dragleave="over = false" @drop.prevent="take($event.dataTransfer.files[0])">
      <svg viewBox="0 0 48 48" aria-hidden="true"><path d="M24 31V9m-9 9l9-9 9 9M8 30v8a3 3 0 003 3h26a3 3 0 003-3v-8" /></svg>
      <b>{{ t('Drop an Excel or CSV file here') }}</b><span class="muted">{{ t('or press to choose one') }}</span>
      <input type="file" accept=".xlsx,.xlsm,.csv,.tsv,.txt" @change="take($event.target.files[0])">
    </label>
    <JobWatch v-else-if="job" :job="job" />
    <div v-else-if="busy === 'read'" class="empty">{{ t('Reading the file...') }}</div>
    <div v-else-if="result && result.saved" class="import-done">
      <svg viewBox="0 0 52 52" aria-hidden="true"><circle cx="26" cy="26" r="24" /><path d="M14 27l8 8 16-17" /></svg>
      <h3><CountUp :value="good" :show="whole" arrive /> {{ t('record(s) saved') }}</h3>
      <p class="muted">{{ t('{0} new, {1} changed', formatNumber(result.created), formatNumber(result.updated)) }}</p>
      <p v-if="result.failed.length">{{ t('{0} line(s) were left out.', formatNumber(result.failed.length)) }} <button class="btn" type="button" @click="badFile">{{ t('Get them as a file') }}</button></p>
      <div v-if="warned.length" class="import-said" role="status">
        <b>{{ t('Worth a look:') }}</b>
        <ul>
          <li v-for="(one, at) in warned.slice(0, 50)" :key="at" class="warned"><span class="import-line">{{ t('Line {0}', lineOf(one.row)) }}</span><span v-if="one.column !== null" class="muted">{{ columns[one.column].head }}:</span> {{ one.message }}</li>
        </ul>
        <p v-if="warned.length > 50" class="muted">{{ t('and {0} more', formatNumber(warned.length - 50)) }}</p>
      </div>
    </div>
    <template v-else>
      <div class="import-bar">
        <span class="facet">{{ file.name }}<button class="tag-x" type="button" :aria-label="t('Another file')" @click="again">×</button></span>
        <span class="muted">{{ t('{0} lines', formatNumber(rows.length)) }}</span>
        <label v-if="file.sheets.length > 1">{{ t('Sheet') }} <select class="f-input" :value="file.sheet" @change="read({sheet: $event.target.value})"><option v-for="one in file.sheets" :key="one">{{ one }}</option></select></label>
        <label v-if="file.separator">{{ t('Values parted by') }} <select class="f-input" :value="file.separator" @change="read({separator: $event.target.value})"><option v-for="[sign, label] in separators" :key="sign" :value="sign">{{ label }}</option></select></label>
        <label><input v-model="headed" type="checkbox" @change="match"> {{ t('The first line says what the columns are') }}</label>
        <label>{{ t('Days') }} <select v-model="ways.dates" class="f-input" @change="own.dates = ways.dates"><option value="iso">2026-12-31</option><option value="dmy">31/12/2026</option><option value="mdy">12/31/2026</option></select></label>
        <label>{{ t('Numbers') }} <select v-model="ways.decimal" class="f-input" @change="own.decimal = ways.decimal"><option value=".">1,234.50</option><option value=",">1.234,50</option></select></label>
        <label :title="t('Otherwise nothing is noted in their history and nobody is told.')"><input v-model="ways.tracking" type="checkbox"> {{ t('Note it in the records\' history') }}</label>
      </div>
      <div class="import-scroll">
        <table class="grid">
          <thead><tr><th>{{ t('In the file') }}</th><th>{{ t('For example') }}</th><th /><th>{{ t('Goes into') }}</th></tr></thead>
          <tbody>
            <tr v-for="column in columns" :key="column.at" class="import-row record-row" :class="{out: !names[column.at], bad: wrong.some((one) => one.column === column.at)}" :style="{'--i': staggerOf(column.at)}">
              <td>{{ column.head }}</td>
              <td class="import-says muted">{{ column.says.join(' · ') }}</td>
              <td class="import-arrow" aria-hidden="true">{{ names[column.at] ? '→' : '' }}</td>
              <td><FieldMenu :options="options" :chosen="[names[column.at]]" :none="t('Not imported')" @pick="(name) => choose(column.at, name)">{{ labelOf(names[column.at]) }} ▾</FieldMenu></td>
            </tr>
          </tbody>
        </table>
      </div>
      <div v-if="result" class="import-said" :class="{fine: !wrong.length}" role="status">
        <b v-if="!wrong.length">✓ {{ t('All {0} record(s) can be saved. Nothing is saved yet.', formatNumber(good)) }}</b>
        <b v-else>{{ t('{0} of the lines cannot be saved; {1} record(s) can.', formatNumber(result.failed.length), formatNumber(good)) }} {{ t('Nothing is saved.') }}</b>
        <ul>
          <li v-for="(one, at) in [...wrong, ...warned].slice(0, 50)" :key="at" :class="{warned: one.warning}"><span class="import-line">{{ t('Line {0}', lineOf(one.row)) }}</span><span v-if="one.column !== null" class="muted">{{ columns[one.column].head }}:</span> {{ one.message }}</li>
        </ul>
        <p v-if="wrong.length + warned.length + result.more_problems > 50" class="muted">{{ t('and {0} more', formatNumber(wrong.length + warned.length + result.more_problems - 50)) }}</p>
      </div>
    </template>
    <template #foot>
      <template v-if="result && result.saved">
        <span class="grow" />
        <button class="btn" type="button" @click="$emit('close')">{{ t('Close') }}</button>
        <button class="btn primary" type="button" @click="$emit('show', result.ids)">{{ t('Show them') }}</button>
      </template>
      <template v-else-if="job">
        <span class="grow" />
        <button class="btn" type="button" @click="$emit('close')">{{ t('Close, and let it go on') }}</button>
      </template>
      <template v-else>
        <button v-if="wrong.length" class="btn" type="button" :disabled="Boolean(busy)" @click="badFile">{{ t('Get the bad lines as a file') }}</button>
        <span class="grow" />
        <button class="btn quiet" type="button" :disabled="Boolean(busy)" @click="$emit('close')">{{ t('Cancel') }}</button>
        <button v-if="rows.length" class="btn" type="button" :disabled="Boolean(busy) || !used" @click="run('test')">{{ busy === 'test' ? t('Trying...') : t('Try it out') }}</button>
        <button v-if="wrong.length && good" class="btn primary" type="button" :disabled="Boolean(busy)" @click="run('good')">{{ busy === 'good' ? t('Saving...') : t('Save the {0} good ones', formatNumber(good)) }}</button>
        <button v-else-if="rows.length" class="btn primary" type="button" :disabled="Boolean(busy) || !used || Boolean(wrong.length)" @click="run('save')">{{ busy === 'save' ? t('Saving...') : t('Import') }}</button>
      </template>
    </template>
  </DialogBox>
</template>
