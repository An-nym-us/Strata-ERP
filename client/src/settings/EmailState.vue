<script>
// How email stands, on the Settings screen: what goes out and what comes in, each with a mark that says at a glance whether
// it works, when it last did and what went wrong, a button for a test letter, and the letters somebody has to look at. It is
// read when the screen opens and after a test; what each line leads to is looked after there.
import { computed, onMounted, ref } from 'vue'
import { useRoute, useRouter } from 'vue-router'

import { api } from '../server/api.js'
import { formatMoment } from '../server/moments.js'
import { attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { fetchingLook, sendingLook } from './email-state.js'
import { actionAddress } from './settings.js'

export default {
  name: 'EmailState',

  setup(_props, { expose }) {
    expose({})
    const route = useRoute()
    const router = useRouter()
    const now = ref(null) // what res.config.settings.mail_state gives
    const busy = ref(false)
    const problem = ref('') // why the last test letter did not go: it stays until the next
    const ask = (method) => api.call('res.config.settings', [], method, [])
    const read = async () => {
      now.value = JSON.parse(await ask('mail_state'))
    }
    onMounted(() => attempt(read))
    const sending = computed(() => (problem.value ? 'bad' : sendingLook(now.value)))
    const boxes = computed(() => now.value.fetching.map((one) => ({ ...one, look: fetchingLook(one, now.value.silent) })))
    const test = async () => {
      busy.value = true
      problem.value = ''
      try {
        notify(await ask('mail_test'), 'ok', null, null, 8)
      } catch (failure) {
        problem.value = failure.message
      }
      await attempt(read)
      busy.value = false
    }
    const open = (name, filter = '') => {
      const address = actionAddress(now.value.actions[name], route.query)
      return router.push(filter ? { ...address, query: { ...address.query, f: filter } } : address)
    }
    return { now, sending, boxes, busy, problem, test, open, formatMoment, t }
  },
}
</script>

<template>
  <div v-if="now" class="email-state">
    <p v-if="now.silent" class="email-state-silent">{{ t('This database is a silent copy: no email goes out and none is fetched until that is ended under General Settings.') }}</p>
    <section class="email-state-card">
      <h4>{{ t('Going out') }}</h4>
      <div class="setting-now" :class="sending">
        <span class="setting-now-mark" aria-hidden="true">{{ sending === 'good' ? '✓' : sending === 'bad' ? '!' : '?' }}</span>
        <span class="email-state-words">
          <b>{{ now.sending.from || t('No sender address') }}</b> <small v-if="now.sending.server" class="muted">{{ t('through {0}', now.sending.server) }}</small>
          <span v-if="now.sending.problem" class="setting-now-problem">{{ now.sending.problem }}</span>
          <span v-else-if="now.sending.last_error" class="setting-now-problem">{{ t('The newest letter did not go out: {0}', now.sending.last_error) }}</span>
          <span v-else-if="sending === 'open'" class="setting-now-line">{{ t('Nothing has gone out yet. Send a test letter to see whether it works.') }}</span>
          <span v-if="now.sending.last_sent" class="muted setting-now-line">{{ t('Last sent {0}', formatMoment(now.sending.last_sent, 'minute')) }}</span>
          <span v-if="now.sending.tested_on" class="muted setting-now-line">{{ t('Last test letter {0}', formatMoment(now.sending.tested_on, 'minute')) }}</span>
        </span>
      </div>
      <p v-if="problem" class="email-state-why" role="alert">{{ problem }}</p>
      <div class="email-state-acts">
        <button v-if="!now.sending.problem" class="btn" type="button" :disabled="busy" @click="test">{{ busy ? t('Sending it...') : t('Send a test letter') }}</button>
        <button class="btn link" type="button" @click="open('mail_server')">→ {{ t('Mail servers') }}</button>
      </div>
    </section>
    <section class="email-state-card">
      <h4>{{ t('Coming in') }}</h4>
      <div v-if="!boxes.length" class="open setting-now">
        <span class="setting-now-mark" aria-hidden="true">?</span>
        <span class="email-state-words"><b>{{ t('No mailbox') }}</b><span class="setting-now-line">{{ t('Answers go to whoever wrote, and do not come onto the records by themselves.') }}</span></span>
      </div>
      <div v-for="one in boxes" :key="one.id" class="setting-now" :class="one.look">
        <span class="setting-now-mark" aria-hidden="true">{{ one.look === 'good' ? '✓' : one.look === 'bad' ? '!' : '?' }}</span>
        <span class="email-state-words">
          <b>{{ one.email }}</b> <small class="muted">{{ one.name }}</small>
          <span v-if="one.problem" class="setting-now-problem">{{ one.problem }}</span>
          <span class="muted setting-now-line">{{ one.looked ? t('Last looked {0}', formatMoment(one.looked, 'minute')) : t('Not looked into yet: that happens every minute.') }}</span>
        </span>
      </div>
      <div class="email-state-acts"><button class="btn link" type="button" @click="open('fetchmail_server')">→ {{ t('Incoming mailboxes') }}</button></div>
    </section>
    <div class="email-state-counts">
      <button class="email-state-count" type="button" @click="open('mail_mail', 'waiting')"><b>{{ now.waiting }}</b> {{ t('waiting to go out') }}</button>
      <button class="email-state-count" :class="{bad: now.failed}" type="button" @click="open('mail_mail', 'failed')"><b>{{ now.failed }}</b> {{ t('not sent in 30 days') }}</button>
      <button class="email-state-count" :class="{awaits: now.to_sort}" type="button" @click="open('mail_received', 'to_sort')"><b>{{ now.to_sort }}</b> {{ t('to sort') }}</button>
      <span class="email-state-count" :class="{bad: now.people_stuck}"><b>{{ now.people }}</b> {{ now.people === 1 ? t('own mailbox') : t('own mailboxes') }}<template v-if="now.people_stuck">, {{ t('{0} stuck', now.people_stuck) }}</template></span>
    </div>
  </div>
</template>
