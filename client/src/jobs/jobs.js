// Background jobs as the person sees them: their own in the top bar, with how far each is, and for who holds Settings
// how many failed that nobody has looked at. Looked at often while something runs, once a minute otherwise.
import { onBeforeUnmount, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { toServerText } from '../server/moments.js'
import { untilGiven } from '../shared/in-turn.js'
import { notify, state } from '../shared/store.js'
import { t } from '../shared/texts.js'

const OFTEN = 1500
const SELDOM = 60000
const MOST = 8 // shown in the bar
export const JOB_FIELDS = ['name', 'progress', 'problem', 'settled', 'nextcall', 'failures', 'stopping', 'date_done', 'saves_as_it_goes']
export const AS_JOB = 500 // an import of more lines than this runs in the background
export const EXPORT_AS_JOB = 20000 // an export of more records than this runs in the background, and the screen stays free

export const jobs = reactive({ mine: [], failed: 0 })

export const isGoing = (job) => ['waiting', 'running'].includes(job.progress.state)
// What a job that is over says of itself: why it failed, or that what came of it was let go of.
export const toldOf = (job) => (['failed', 'done'].includes(job.progress.state) && job.problem) || ''
// How far a job is, from 0 to 1; null while it has not said.
export const shareOf = ({ state: at, done, total }) => (at === 'done' ? 1 : total > 0 ? Math.min(1, done / total) : null)
export const jobWords = () => ({ waiting: t('Waiting'), running: t('Running'), done: t('Done'), failed: t('Failed'), stopped: t('Stopped') })

// What to say of the jobs that ended since the last look: [{ text, kind }].
export function endedSince(before, now) {
  const went = new Map(before.filter(isGoing).map((job) => [job.id, job]))
  return now.filter((job) => went.has(job.id) && ['done', 'failed'].includes(job.progress.state)).map((job) => (job.progress.state === 'done' ? { text: t('{0}: done', job.name), kind: 'ok' } : { text: t('{0}: it did not work. {1}', job.name, job.problem || ''), kind: 'error' }))
}

let timer = null
let watched = 0 // a window follows this one: the bar need not say that it ended
// `look` again after a while; a window nobody sees waits on.
const later = (look) => {
  clearTimeout(timer)
  timer = setTimeout(() => (document.visibilityState === 'visible' ? look() : later(look)), jobs.mine.some(isGoing) ? OFTEN : SELDOM)
}

// asked once: the bar looks again by itself (keepLookingAtJobs)
const ask = (domain, fields, limit) => api.model('ir.job', 'search_read', { domain, fields, limit, order: 'id desc' }, true)

export async function lookAtJobs() {
  const asking = session.user
  if (!asking || asking.must_change_password || asking.must_set_up_two_factor) {
    return
  }
  const yesterday = toServerText(Date.now() - 86400000)
  try {
    const mine = (await ask([['user_id', '=', asking.uid], '|', ['create_date', '>', yesterday], ['state', 'in', ['waiting', 'running']]], JOB_FIELDS, MOST)).records
    // asked once: as above
    const failed = asking.is_admin ? await api.model('ir.job', 'count', { domain: [['state', '=', 'failed'], ['settled', '=', false]] }, true) : null
    if (session.user === asking) {
      endedSince(jobs.mine, mine).filter((one, at) => at === 0 && !watched).forEach((one) => notify(one.text, one.kind))
      jobs.mine = mine
      jobs.failed = failed ? failed.count : mine.filter((job) => job.progress.state === 'failed' && !job.settled).length
    }
  } catch {
    // the server is away, or this person has no jobs to see: the next look says
  }
  later(lookAtJobs)
}

export function keepLookingAtJobs() {
  const stop = () => {
    clearTimeout(timer)
    Object.assign(jobs, { mine: [], failed: 0 }) // the next person to log in here sees none of it
  }
  return { start: lookAtJobs, stop }
}

// Follows one job until it is over, for as long as the component lives: `seen` is given the job at every look.
// Gives the job as it ended, with its result; null when the component went first.
export function useFollowing() {
  let here = true
  onBeforeUnmount(() => (here = false))
  return async (id, seen) => {
    watched += 1
    lookAtJobs()
    try {
      const { job: ended } = await untilGiven(async () => {
        if (!here) {
          return { job: null }
        }
        // asked once: looked at again and again while the job runs
        const [job] = (await api.model('ir.job', 'read', { ids: [id], fields: [...JOB_FIELDS, 'result'] }, true)).records
        seen(job)
        if (!isGoing(job)) {
          return { job }
        }
        await new Promise((done) => {
          setTimeout(done, 400)
        })
        return null
      })
      return ended
    } finally {
      watched -= 1
    }
  }
}

// 'stop', 'try_again' or 'put_aside', and a look at what came of it.
export async function tellJob(id, what) {
  await api.call('ir.job', [id], what, [])
  await lookAtJobs()
}

export const openJob = (id) => (state.job = id)
