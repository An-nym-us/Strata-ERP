<script>
// Switching two-factor login on, in three steps: the password again, the picture the phone scans and the code it
// then shows, and the ten backup codes. `done` comes after the person says they have them.
import { computed, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { phoneAddress, qrPath } from './qr.js'
import ShownOnce from '../shared/ShownOnce.vue'
import { focus } from '../shared/focus.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'

export default {
  name: 'TwoFactorSetUp',
  directives: { focus },
  components: { ShownOnce },
  emits: ['done'],

  setup(_props, { expose }) {
    expose({})
    const data = reactive({ password: '', secret: '', code: '', codes: [], busy: false, problem: '' })
    const begin = () =>
      submitForm(data, async () => {
        const { secret } = await api.beginTwoFactor(data.password)
        Object.assign(data, { secret, password: '' })
      })
    // A code counts once: it is typed anew whatever the answer was.
    const confirm = () =>
      submitForm(
        data,
        async () => {
          const { codes } = await api.confirmTwoFactor(data.code)
          Object.assign(data, { codes, code: '' })
        },
        (failure) => {
          Object.assign(data, failure.code === 'begin_again' ? { code: '', secret: '' } : { code: '' })
        },
      )
    const picture = computed(() => (data.secret ? qrPath(phoneAddress(session.user.login, data.secret)) : ''))
    const inFours = computed(() => data.secret.replace(/(.{4})(?=.)/gu, '$1 '))
    return { data, begin, confirm, picture, inFours, t }
  },
}
</script>

<template>
  <div v-if="data.codes.length" class="two-step">
    <p>{{ t('Two-factor login is on.') }}</p>
    <ShownOnce class="two-codes" :text="data.codes.join('\n')" :hint="t('Save these 10 backup codes somewhere safe, on paper for example. If you lose your phone, each one lets you in once. You will not see them again.')" />
    <button class="btn entry-go primary" type="button" @click="$emit('done')">{{ t('I have saved them') }}</button>
  </div>
  <form v-else-if="data.secret" class="two-step" @submit.prevent="confirm">
    <p class="muted">{{ t('Open an authenticator app on your phone, such as Google Authenticator or Microsoft Authenticator. Scan this picture with it, then type the 6 numbers it shows for Strata.') }}</p>
    <svg class="two-picture" viewBox="-4 -4 49 49" role="img" :aria-label="t('A picture for your phone to scan')"><rect x="-4" y="-4" width="49" height="49" fill="#fff" /><path :d="picture" fill="#000" /></svg>
    <p class="muted">{{ t('If you cannot scan it, type this into the app:') }} <code class="two-key">{{ inFours }}</code></p>
    <label class="entry-field">
      <span>{{ t('6-digit code') }}</span>
      <input v-model="data.code" v-focus class="f-input" name="code" inputmode="numeric" autocomplete="one-time-code" required>
    </label>
    <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
    <button class="btn entry-go primary" type="submit" :disabled="data.busy">{{ t('Switch on') }}</button>
  </form>
  <form v-else class="two-step" @submit.prevent="begin">
    <label class="entry-field">
      <span>{{ t('Your password') }}</span>
      <input v-model="data.password" class="f-input" name="two-password" type="password" autocomplete="current-password" required>
    </label>
    <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
    <button class="btn entry-go primary" type="submit" :disabled="data.busy">{{ t('Set it up') }}</button>
  </form>
</template>
