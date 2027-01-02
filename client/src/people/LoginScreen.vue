<script>
// The screen before every other: a login and a password, and then the code of who has two-factor
// login; or a passkey instead of all of it. The server keeps the session in a cookie scripts cannot read, so nothing is stored here.
// Who forgot their password asks for a link by mail, where the server can send one.
import { onMounted, reactive, ref } from 'vue'

import { answerQuestion, passkeysWork } from './passkeys.js'
import { api } from '../server/api.js'
import { logIn, logInByPasskey } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'

export default {
  name: 'LoginScreen',
  directives: { focus },

  setup(_props, { expose }) {
    expose({})
    const login = ref('')
    const password = ref('')
    const code = ref('')
    const trust = ref(false)
    const second = ref(false) // the password was right, and the code is asked for
    const backup = ref(false) // a backup code is typed, for want of the phone
    const problem = ref('')
    const busy = ref(false)
    const offered = ref(false) // a link can go out by mail to who forgot their password
    const forgot = ref(false) // they asked for one, and type their login
    const asked = ref(false) // and it was sent, if that login has an address
    onMounted(async () => {
      offered.value = (await api.forgotOffered().catch(() => ({}))).offered === true
    })
    const form = reactive({ busy, problem })
    const askLink = () =>
      submitForm(form, async () => {
        await api.askForgotLink(login.value)
        asked.value = true
      })
    const toForgot = (on) => {
      forgot.value = on
      asked.value = false
      problem.value = ''
    }
    // From the phone's code to a backup code, and back.
    const swap = () => {
      backup.value = !backup.value
      code.value = ''
      problem.value = ''
    }
    const back = () => {
      second.value = false
      backup.value = false
      password.value = ''
    }
    const byPasskey = () => submitForm(form, async () => logInByPasskey(await answerQuestion()))
    // The password was right, and the code is asked for: no refusal, but anything else is.
    const askCode = (failure) => {
      if (failure.code !== 'code_required') {
        throw failure
      }
      second.value = true
    }
    // What was typed stays where no answer came, for the same button to try again. Nothing tries by itself: a code counts as an
    // attempt, and is used up where the login went well and only its answer was lost. That too many attempts are waiting ('busy') is
    // said in words of its own.
    const refused = (failure) => {
      if (failure.unanswered) {
        return failure.code ? '' : t('The server cannot be reached at the moment. What you typed is still here: try again in a moment.')
      }
      const wrongBackup = failure.code === 'wrong_code' && backup.value
      code.value = ''
      if (!['wrong_code', 'code_locked'].includes(failure.code)) {
        back()
      }
      return wrongBackup ? t('That backup code is wrong, or it was used already.') : ''
    }
    const submit = () => submitForm(form, () => logIn(login.value, password.value, second.value ? { code: code.value, trust: trust.value } : {}).catch(askCode), refused)
    return { login, password, code, trust, second, backup, problem, busy, offered, forgot, asked, submit, back, swap, byPasskey, askLink, toForgot, works: passkeysWork(), t }
  },
}
</script>

<template>
  <form v-if="forgot" class="entry" @submit.prevent="askLink">
    <h1 class="entry-brand"><span class="brand-mark" />Strata</h1>
    <h2 class="entry-ask">{{ t('Forgot your password?') }}</h2>
    <p v-if="asked" class="entry-hint" role="status">{{ t('If {0} has an email address here, a link to choose a new password is on its way. It works once, for a day.', login) }}</p>
    <template v-else>
      <p class="entry-hint">{{ t('Type your login, and a link to choose a new password goes to your email address.') }}</p>
      <label class="entry-field">
        <span>{{ t('Login') }}</span>
        <input v-model="login" v-focus class="f-input" name="login" autocomplete="username" autocapitalize="none" spellcheck="false" required>
      </label>
      <p v-if="problem" class="entry-problem" role="alert">{{ problem }}</p>
      <button class="btn entry-go primary" type="submit" :disabled="busy">{{ t('Send me a link') }}</button>
    </template>
    <button class="btn entry-leave link" type="button" @click="toForgot(false)">{{ t('Back to the login') }}</button>
  </form>
  <form v-else class="entry" @submit.prevent="submit">
    <h1 class="entry-brand"><span class="brand-mark" />Strata</h1>
    <template v-if="second">
      <h2 class="entry-ask">{{ backup ? t('Enter a backup code') : t('Enter the code from your phone') }}</h2>
      <p class="entry-hint">{{ backup ? t('These are the 10 codes you saved when you switched this on. Each one works once. If you have none left, ask the person who manages users to switch the phone code off for you.') : t('Open the app you set up for logging in, such as Google Authenticator. Find Strata in it and type the 6 numbers you see.') }}</p>
      <label :key="backup" class="entry-field">
        <span>{{ backup ? t('Backup code') : t('6-digit code') }}</span>
        <input v-model="code" v-focus class="f-input" name="code" :inputmode="backup ? 'text' : 'numeric'" :autocomplete="backup ? 'off' : 'one-time-code'" autocapitalize="none" spellcheck="false" required>
      </label>
      <label class="entry-check"><input v-model="trust" type="checkbox" name="trust"> {{ t('This is my own computer: do not ask me here again for 90 days') }}</label>
    </template>
    <template v-else>
      <label class="entry-field">
        <span>{{ t('Login') }}</span>
        <input v-model="login" v-focus class="f-input" name="login" autocomplete="username" autocapitalize="none" spellcheck="false" required>
      </label>
      <label class="entry-field">
        <span>{{ t('Password') }}</span>
        <input v-model="password" class="f-input" name="password" type="password" autocomplete="current-password" required>
      </label>
    </template>
    <p v-if="problem" class="entry-problem" role="alert">{{ problem }}</p>
    <button class="btn entry-go primary" type="submit" :disabled="busy">{{ busy ? t('Checking...') : t('Log in') }}</button>
    <button v-if="works && !second" class="btn entry-go" type="button" :disabled="busy" @click="byPasskey">{{ t('Log in with a passkey') }}</button>
    <button v-if="offered && !second" class="btn entry-leave link" type="button" name="forgot" @click="toForgot(true)">{{ t('Forgot your password?') }}</button>
    <button v-if="second" class="btn entry-leave link" type="button" name="swap" @click="swap">{{ backup ? t('Use my phone instead') : t('I do not have my phone') }}</button>
    <button v-if="second" class="btn entry-leave link" type="button" @click="back">{{ t('Back to the password') }}</button>
  </form>
</template>
