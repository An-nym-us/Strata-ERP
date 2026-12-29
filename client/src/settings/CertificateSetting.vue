<script>
// The certificate encrypted connections show, on the Settings screen: the one given here, or a word that the server uses the
// one it was started with. A new one is checked by the server before anything changes; what is wrong with it is listed in
// plain words. It is done at once, apart from the Save of the screen around it. Who may do it is the server's to say.
import { computed, onMounted, reactive, ref } from 'vue'

import { api } from '../server/api.js'
import { bytesOf } from '../shared/exchange.js'
import { attempt, notify, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'

export default {
  name: 'CertificateSetting',

  setup(_props, { expose }) {
    expose({})
    const kept = ref(null) // { stored, name, names, issuer, fingerprint, ends_at, days_left }
    const opened = ref(false)
    const busy = ref(false)
    const problems = ref([])
    const given = reactive({ certificate: null, key: null, password: '' })
    const pfx = computed(() => /\.(pfx|p12)$/iu.test(given.certificate?.name || ''))
    onMounted(() => attempt(async () => (kept.value = await api.certificate())))
    const pick = (which, event) => {
      given[which] = event.target.files[0] || null
      problems.value = []
    }
    const close = () => {
      Object.assign(given, { certificate: null, key: null, password: '' })
      problems.value = []
      opened.value = false
    }
    const send = async () => {
      busy.value = true
      problems.value = []
      try {
        const body = { certificate: await bytesOf(given.certificate), ...(given.key && !pfx.value ? { key: await bytesOf(given.key) } : {}), ...(given.password ? { password: given.password } : {}) }
        kept.value = await api.certificate(body)
        close()
        notify(t('The certificate is in use. Browsers show it from the next page they open.'), 'ok')
      } catch (error) {
        problems.value = String(error.message).split('\n')
      }
      busy.value = false
    }
    const forget = async () => {
      if (await sure(t('Forget this certificate? The server goes back to the one it was started with.'), t('Forget'))) {
        await attempt(async () => (kept.value = await api.certificate(undefined, 'forget')))
      }
    }
    return { kept, opened, busy, problems, given, pfx, pick, close, send, forget, t }
  },
}
</script>

<template>
  <div v-if="kept" class="certificate-setting">
    <div v-if="kept.stored" class="setting-now" :class="{bad: kept.days_left < 30}">
      <span class="setting-now-mark" aria-hidden="true">{{ kept.days_left < 30 ? '!' : '✓' }}</span>
      <span>
        <b>{{ kept.names.join(', ') }}</b> <small class="muted">{{ t('from {0}', kept.issuer) }}</small>
        <span :class="kept.days_left < 30 ? 'setting-now-problem' : 'setting-now-line'">{{ kept.days_left < 0 ? t('It has ended: browsers refuse it.') : t('Good until {0}, {1} days from now.', kept.ends_at.slice(0, 10), kept.days_left) }}</span>
        <small class="muted setting-now-line">{{ kept.fingerprint }}</small>
      </span>
      <button class="btn link" type="button" @click="opened = !opened">{{ t('Replace') }}</button>
      <button class="btn link" type="button" @click="forget">{{ t('Forget') }}</button>
    </div>
    <p v-else class="muted">{{ t('The server uses the certificate it was started with: a file named when it started, or Strata’s own, which browsers ask about once.') }}</p>
    <button v-if="!opened && !kept.stored" class="btn" type="button" @click="opened = true">{{ t('Add a certificate') }}</button>
    <form v-if="opened" class="setting-form" @submit.prevent="send">
      <label>{{ t('Certificate (.pem, .crt, or .pfx with its key)') }}<input class="f-input" type="file" accept=".pem,.crt,.cer,.pfx,.p12" required @change="pick('certificate', $event)"></label>
      <label v-if="!pfx">{{ t('Its key (.key or .pem), unless it is in the same file') }}<input class="f-input" type="file" accept=".key,.pem" @change="pick('key', $event)"></label>
      <label>{{ t('Password, if the file has one') }}<input v-model="given.password" class="f-input" type="password" autocomplete="off"></label>
      <p class="muted">{{ t('The key is kept sealed and never shown or sent out again. The password is used once and kept nowhere.') }}</p>
      <ul v-if="problems.length" class="setting-problems" role="alert"><li v-for="(problem, at) in problems" :key="at">{{ problem }}</li></ul>
      <div><button class="btn primary" type="submit" :disabled="busy || !given.certificate">{{ busy ? t('Checking it...') : t('Use this certificate') }}</button> <button class="btn" type="button" @click="close">{{ t('Cancel') }}</button></div>
    </form>
  </div>
</template>
