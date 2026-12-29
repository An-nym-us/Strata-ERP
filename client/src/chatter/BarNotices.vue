<script>
// The bell and the clock in the top bar: what others wrote to the person, and what they have to do.
// The inbox itself is read when the bell's list opens; the numbers are looked at once a minute.
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'
import { useRouter } from 'vue-router'

import { api } from '../server/api.js'
import { cutNames, dueOf } from './chatter.js'
import { inbox, keepLooking, look, recordRoute } from './inbox.js'
import { useLive } from '../server/live.js'
import { formatMoment } from '../server/moments.js'
import { questions } from '../shared/newest.js'
import { attempt } from '../shared/store.js'
import { t } from '../shared/texts.js'
import ActivityIcon from './ActivityIcon.vue'
import BarDrop from '../app/BarDrop.vue'
import FaceMark from '../shared/FaceMark.vue'

export default {
  name: 'BarNotices',
  components: { ActivityIcon, BarDrop, FaceMark },

  setup(_props, { expose }) {
    expose({})
    const router = useRouter()
    const looking = keepLooking()
    const entries = ref(null)
    const unread = ref(true) // only what is unread, or everything
    const more = ref(false)
    const { ask, begin, follow } = useLive()
    const askWhatWaits = () => {
      begin()
      return ask('mail.notification', 'call/inbox', { ids: [], args: [true, 0] }, true).catch(() => null)
    }
    onMounted(() => {
      looking.start()
      return askWhatWaits()
    })
    onBeforeUnmount(looking.stop)
    const due = computed(() => inbox.late + inbox.today)
    const short = (count) => (count > 99 ? '99+' : count)
    const asked = questions()
    const takeIn = (got, older) => {
      more.value = got.more
      entries.value = older ? [...entries.value, ...got.entries] : got.entries
    }
    const read = (older = false) =>
      attempt(async () => {
        const isWanted = asked.begin()
        const got = JSON.parse(await api.call('mail.notification', [], 'inbox', [unread.value, older ? entries.value.at(-1).id : 0], true))
        if (isWanted()) {
          takeIn(got, older)
        }
      })
    // Something new for the person, or read elsewhere: the bell and the open list say it at once.
    follow(async () => {
      await askWhatWaits()
      look()
      return entries.value && read()
    }, { atOnce: true })
    const only = (on) => {
      unread.value = on
      return read()
    }
    const why = (entry) => ({ mention: t('named you'), comment: t('wrote'), assigned: t('gave this to you'), undelivered: t('Your email did not arrive'), returned: t('An email says that yours did not arrive'), to_sort: t('An email about this waits to be sorted'), notice: t('has a notice about the server') })[entry.reason]
    // Away from the list first: it stays open while something in it has the focus.
    const leave = () => document.activeElement && document.activeElement.blur()
    const go = async (entry) => {
      leave()
      if (!entry.read) {
        await attempt(() => api.call('mail.notification', [], 'mark_read', [entry.id]))
        look()
      }
      await router.push(recordRoute(entry.model, entry.res_id))
    }
    const open = (activity) => {
      leave()
      return router.push(recordRoute(activity.model, activity.res_id))
    }
    const clear = async () => {
      await attempt(() => api.call('mail.notification', [], 'mark_all_read', []))
      await Promise.all([read(), look()])
    }
    return { inbox, entries, unread, more, due, short, read, only, why, go, open, clear, look, dueOf, cutNames, formatMoment, t }
  },
}
</script>

<template>
  <BarDrop class="bar-notice" :title="t('What you have to do')" @look="look()">
    <template #head><button class="bar-icon bar-link" type="button" :title="t('What you have to do')" :aria-label="t('What you have to do')"><ActivityIcon icon="clock" /><span v-if="due" :key="due" class="bar-count" :class="{late: inbox.late}">{{ short(due) }}</span></button></template>
    <div class="notice-title"><b>{{ t('What you have to do') }}</b></div>
    <div class="notice-sums"><span class="late"><b>{{ inbox.late }}</b>{{ t('Late') }}</span><span class="today"><b>{{ inbox.today }}</b>{{ t('Today') }}</span><span class="planned"><b>{{ inbox.planned }}</b>{{ t('Later') }}</span></div>
    <div class="notice-scroll">
      <button v-for="one in inbox.activities" :key="one.model + one.id" class="notice" type="button" @click="open(one)"><span class="act-badge" :class="dueOf(one.date).tone"><ActivityIcon :icon="one.icon" /></span><span class="notice-text"><b>{{ one.record }}</b><span>{{ one.summary || one.type }}</span></span><span class="notice-when" :class="dueOf(one.date).tone">{{ dueOf(one.date).text }}</span></button>
      <p v-if="!inbox.activities.length" class="muted notice-none">{{ t('Nothing planned for you.') }}</p>
    </div>
  </BarDrop>
  <BarDrop class="bar-notice" :title="t('Inbox')" @look="read()">
    <template #head><button class="bar-icon bar-link" type="button" :title="t('Inbox')" :aria-label="t('Inbox')"><ActivityIcon icon="bell" /><span v-if="inbox.unread" :key="inbox.unread" class="bar-count">{{ short(inbox.unread) }}</span></button></template>
    <div class="notice-title"><b>{{ t('Inbox') }}</b>
      <span class="notice-tabs"><button class="tab" :class="{on: unread}" type="button" @click="only(true)">{{ t('Unread') }}</button><button class="tab" :class="{on: !unread}" type="button" @click="only(false)">{{ t('All') }}</button></span>
      <button v-if="inbox.unread" class="act-tool" type="button" @click="clear">{{ t('Mark all read') }}</button>
    </div>
    <div class="notice-scroll">
      <button v-for="entry in entries || []" :key="entry.id" class="notice" :class="{unread: !entry.read}" type="button" @click="go(entry)"><FaceMark :name="entry.author" /><span class="notice-text"><span><b v-if="!['undelivered', 'returned', 'to_sort'].includes(entry.reason)">{{ entry.author || t('The system') }}</b> <span :class="entry.reason">{{ why(entry) }}</span></span><b>{{ entry.record }}</b><span v-if="entry.body" class="notice-body"><template v-for="(part, at) in cutNames(entry.body, entry.mentions)" :key="at"><span v-if="part.name" class="msg-name">{{ part.name }}</span><template v-else>{{ part.text }}</template></template></span><time class="muted">{{ formatMoment(entry.date) }}</time></span></button>
      <p v-if="entries && !entries.length" class="muted notice-none">{{ unread ? t('All read.') : t('Nothing here yet.') }}</p>
      <button v-if="more" class="btn quiet" type="button" @click="read(true)">{{ t('Show older') }}</button>
    </div>
  </BarDrop>
</template>
