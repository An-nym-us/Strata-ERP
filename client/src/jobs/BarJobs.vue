<script>
// The background jobs in the top bar: a ring that turns while something runs, red when something failed. It is there
// only while there is something to say.
import { computed, onBeforeUnmount, onMounted } from 'vue'
import { useRouter } from 'vue-router'

import { session } from '../server/api.js'
import { isGoing, jobs, keepLookingAtJobs, lookAtJobs, openJob } from './jobs.js'
import { recordRoute } from '../chatter/inbox.js'
import { formatMoment } from '../server/moments.js'
import { t } from '../shared/texts.js'
import BarDrop from '../app/BarDrop.vue'
import JobMark from './JobMark.vue'

export default {
  name: 'BarJobs',
  components: { BarDrop, JobMark },

  setup(_props, { expose }) {
    expose({})
    const router = useRouter()
    const looking = keepLookingAtJobs()
    onMounted(looking.start)
    onBeforeUnmount(looking.stop)
    const now = computed(() => jobs.mine.find((job) => job.progress.state === 'running') || jobs.mine.find(isGoing))
    const shown = computed(() => (now.value ? now.value.progress : jobs.failed ? { state: 'failed' } : { state: 'done' }))
    const leave = () => document.activeElement && document.activeElement.blur()
    const open = (job) => {
      leave()
      openJob(job.id)
    }
    const all = () => {
      leave()
      const { params, query } = recordRoute('ir.job', 0)
      return router.push({ name: 'action', params: { action: params.action, trail: [] }, query })
    }
    return { jobs, now, shown, open, all, lookAtJobs, session, formatMoment, t }
  },
}
</script>

<template>
  <BarDrop v-if="jobs.mine.length || jobs.failed" class="bar-notice" :title="t('Background jobs')" @look="lookAtJobs()">
    <template #head><button class="bar-icon bar-link" type="button" :title="t('Background jobs')" :aria-label="t('Background jobs')"><JobMark :progress="shown" /><span v-if="jobs.failed" :key="jobs.failed" class="bar-count late">{{ jobs.failed > 99 ? '99+' : jobs.failed }}</span></button></template>
    <div class="notice-title"><b>{{ t('Background jobs') }}</b><button v-if="session.user.is_admin" class="act-tool" type="button" @click="all">{{ t('Show all') }}</button></div>
    <div class="notice-scroll">
      <button v-for="job in jobs.mine" :key="job.id" class="notice" type="button" @click="open(job)"><JobMark :progress="job.progress" /><span class="notice-text"><b>{{ job.name }}</b><span>{{ job.progress.state === 'failed' ? job.problem : job.progress.total ? t('{0} of {1}', job.progress.done, job.progress.total) : '' }}</span></span><span class="notice-when">{{ job.date_done ? formatMoment(job.date_done) : '' }}</span></button>
      <p v-if="jobs.failed && !jobs.mine.length" class="muted notice-none">{{ t('{0} job(s) failed and nobody has looked yet.', jobs.failed) }}</p>
    </div>
  </BarDrop>
</template>
