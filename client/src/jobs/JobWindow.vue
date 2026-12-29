<script>
// One background job in a window of its own, opened from the top bar: how far it is, and what came of it.
import { computed, onMounted, ref } from 'vue'

import { api } from '../server/api.js'
import { badLines, saveFile } from '../shared/exchange.js'
import { addressOf, sizeText } from '../files/files.js'
import { isGoing, tellJob, toldOf, useFollowing } from './jobs.js'
import { formatMoment, formatNumber } from '../server/moments.js'
import { attempt, state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'
import JobMark from './JobMark.vue'
import JobWatch from './JobWatch.vue'

export default {
  name: 'JobWindow',
  components: { DialogBox, JobMark, JobWatch },
  props: { id: Number },

  setup(props, { expose }) {
    expose({})
    const job = ref(null)
    const follow = useFollowing()
    const watchIt = () => attempt(() => follow(props.id, (now) => (job.value = now)))
    onMounted(watchIt)
    const close = () => (state.job = 0)
    const result = computed(() => job.value && job.value.result)
    const tell = async (what) => {
      await attempt(() => tellJob(props.id, what))
      return watchIt()
    }
    // The lines an import left out, as they stood in the file, with what was wrong beside them.
    const badFile = () =>
      attempt(async () => {
        const { failed, lines, problems } = result.value
        const placed = problems.map((one) => ({ ...one, row: failed.indexOf(one.row) })).filter((one) => one.row >= 0)
        const rows = badLines(lines.heads, lines.rows, lines.rows.map((row, at) => at), placed)
        saveFile(await api.sheets('write', { name: `${job.value.name} - ${t('lines to put right')}`, format: 'xlsx', rows }))
      })
    // What became of one that was stopped or failed. A delete in steps keeps what it did, and goes on only from a stop:
    // once it failed, the records it had not removed are there again.
    const ended = ({ progress, saves_as_it_goes: keeps }) =>
      (progress.state === 'stopped'
        ? keeps ? t('Stopped. What was done so far is saved.') : t('Stopped. Nothing of it was saved.')
        : keeps ? t('It did not get to the end. What was done before is saved.') : t('It did not work. Nothing of it was saved.'))
    const mayGoOn = ({ progress, saves_as_it_goes: keeps }) => progress.state === 'stopped' || (progress.state === 'failed' && !keeps)
    return { job, result, ended, mayGoOn, isGoing, toldOf, close, tell, badFile, addressOf, sizeText, formatNumber, formatMoment, t }
  },
}
</script>

<template>
  <DialogBox :title="job ? job.name : t('Background job')" @close="close">
    <div v-if="!job" class="empty">{{ t('Cooking...') }}</div>
    <JobWatch v-else-if="isGoing(job)" :job="job" />
    <div v-else class="job-watch" role="status">
      <JobMark :progress="job.progress" large />
      <template v-if="job.progress.state === 'done'">
        <template v-if="result && 'created' in result">
          <h3>{{ result.saved ? t('{0} new, {1} changed', formatNumber(result.created), formatNumber(result.updated)) : t('Nothing was saved.') }}</h3>
          <p v-if="result.failed.length">{{ t('{0} line(s) were left out.', formatNumber(result.failed.length)) }} <button v-if="result.lines" class="btn" type="button" @click="badFile">{{ t('Get them as a file') }}</button></p>
        </template>
        <template v-else-if="result && result.file">
          <h3>{{ t('{0} lines written to {1}', formatNumber(result.rows), result.file.name) }}</h3>
          <p><a class="btn primary" :href="addressOf(result.file, 'content')" :download="result.file.name">{{ t('Download') }}</a> <span class="muted">{{ t('{0}, kept for a day', sizeText(result.file.size)) }}</span></p>
        </template>
        <h3 v-else>{{ t('Done') }}</h3>
      </template>
      <h3 v-else>{{ ended(job) }}</h3>
      <p v-if="toldOf(job)" class="job-problem">{{ toldOf(job) }}</p>
      <p v-if="job.date_done" class="muted">{{ formatMoment(job.date_done) }}</p>
    </div>
    <template #foot>
      <span class="grow" />
      <button v-if="job && job.progress.state === 'failed' && !job.settled" class="btn" type="button" @click="tell('put_aside')">{{ t('Put aside') }}</button>
      <button v-if="job && mayGoOn(job)" class="btn primary" type="button" @click="tell('try_again')">{{ job.saves_as_it_goes ? t('Go on') : t('Try again') }}</button>
      <button class="btn" type="button" @click="close">{{ t('Close') }}</button>
    </template>
  </DialogBox>
</template>
