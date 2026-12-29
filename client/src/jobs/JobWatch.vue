<script>
// What a window shows of a job while it runs: the ring, how many are done, about how long it still takes, and that
// nobody has to wait for it.
import { computed, ref, watch } from 'vue'

import { tellJob } from './jobs.js'
import { formatMoment, formatNumber } from '../server/moments.js'
import { attempt } from '../shared/store.js'
import { t } from '../shared/texts.js'
import CountUp from '../shared/CountUp.vue'
import JobMark from './JobMark.vue'

export default {
  name: 'JobWatch',
  components: { CountUp, JobMark },
  props: { job: Object },

  setup(props, { expose }) {
    expose({})
    const began = ref(null) // when the first part was seen done, and how many that were
    const left = ref('')
    watch(() => props.job, (job) => {
      const { state, done, total } = job.progress
      if (state !== 'running' || !done) {
        began.value = null
        left.value = ''
        return
      }
      began.value = began.value && began.value.done <= done ? began.value : { at: Date.now(), done }
      const pace = (done - began.value.done) / (Date.now() - began.value.at)
      const seconds = pace > 0 ? Math.round((total - done) / pace / 1000) : null
      left.value = seconds === null ? '' : seconds < 60 ? t('less than a minute left') : t('about {0} min left', formatNumber(Math.round(seconds / 60)))
    }, { immediate: true })
    const again = computed(() => props.job.progress.state === 'waiting' && props.job.failures > 0)
    const stop = () => attempt(() => tellJob(props.job.id, 'stop'))
    const whole = (done) => formatNumber(Math.round(done))
    return { left, again, stop, whole, formatNumber, formatMoment, t }
  },
}
</script>

<template>
  <div class="job-watch" role="status">
    <JobMark :progress="job.progress" large />
    <h3>{{ job.name }}</h3>
    <p v-if="job.progress.total" class="job-count"><CountUp :value="job.progress.done" :show="whole" /> {{ t('of {0}', formatNumber(job.progress.total)) }}<span v-if="left" class="muted"> · {{ left }}</span></p>
    <p v-else-if="again" class="job-problem">{{ t('It did not work: {0}', job.problem) }}<br>{{ t('It is tried again at {0}.', formatMoment(job.nextcall)) }}</p>
    <p v-else class="muted">{{ job.progress.state === 'waiting' ? t('It starts as soon as its turn comes.') : t('Getting ready...') }}</p>
    <p class="muted">{{ t('You can close this window: the work goes on, and the top bar shows how far it is.') }}</p>
    <button class="btn quiet" type="button" :disabled="job.stopping" @click="stop">{{ job.stopping ? t('Stopping...') : t('Stop it') }}</button>
  </div>
</template>
