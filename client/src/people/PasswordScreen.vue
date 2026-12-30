<script>
// A user chooses a new password: because the server asks for it before anything
// else (the first login, or a password someone else gave), or from the user menu. Only from the
// menu is the current one asked again: at a first login it was typed a moment ago.
import { computed, reactive, ref } from 'vue'

import { session } from '../server/api.js'
import { changePassword, logOut, notify } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import { leastPasswordLength } from './passwords.js'
import { focus } from '../shared/focus.js'

export default {
  name: 'PasswordScreen',
  directives: { focus },

  setup(_props, { expose }) {
    expose({})
    const old = ref('')
    const fresh = ref('')
    const again = ref('')
    const problem = ref('')
    const busy = ref(false)
    const asked = computed(() => Boolean(session.user && session.user.must_change_password))
    const form = reactive({ busy, problem })
    const submit = async () => {
      if (fresh.value !== again.value) {
        problem.value = t('The two new passwords are not the same.')
        return
      }
      await submitForm(form, async () => {
        await changePassword(old.value, fresh.value)
        notify(t('Password changed'), 'ok')
      })
    }
    const leave = async () => {
      if (asked.value) {
        await logOut()
      } else {
        session.changing = false
      }
    }
    const least = computed(leastPasswordLength)
    return { old, fresh, again, problem, busy, asked, least, submit, leave, t }
  },
}
</script>

<template>
  <form class="entry" @submit.prevent="submit">
    <h1 class="entry-title">{{ t('Choose a new password') }}</h1>
    <p v-if="asked" class="entry-hint">{{ t('Before anything else, choose a password of your own.') }}</p>
    <label v-if="!asked" class="entry-field">
      <span>{{ t('Current password') }}</span>
      <input v-model="old" v-focus class="f-input" name="old" type="password" autocomplete="current-password" required>
    </label>
    <label class="entry-field">
      <span>{{ t('New password') }}</span>
      <input v-model="fresh" v-focus="asked" class="f-input" name="new" type="password" autocomplete="new-password" :minlength="least" required>
      <small class="muted">{{ t('{0} characters or more.', least) }}</small>
    </label>
    <label class="entry-field">
      <span>{{ t('New password, again') }}</span>
      <input v-model="again" class="f-input" name="again" type="password" autocomplete="new-password" required>
    </label>
    <p v-if="problem" class="entry-problem" role="alert">{{ problem }}</p>
    <button class="btn entry-go primary" type="submit" :disabled="busy">{{ busy ? t('Checking...') : t('Change password') }}</button>
    <button class="btn entry-leave link" type="button" @click="leave">{{ asked ? t('Log out') : t('Discard') }}</button>
  </form>
</template>
