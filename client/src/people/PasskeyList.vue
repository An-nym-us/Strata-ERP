<script>
// A person's passkeys: what they are called, when they were made and last used. On one's own account one makes them
// and takes them away; with `user` they are another's, for whoever manages users, who only takes them away. Each asks
// for one's own password.
import { onMounted, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { formatValue } from '../shared/format.js'
import { staggerOf } from '../shared/motion.js'
import { makePasskey, passkeysWork } from './passkeys.js'
import { attempt, notify } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'

export default {
  name: 'PasskeyList',
  directives: { focus },
  props: { user: { type: Number, default: 0 } },

  setup(props, { expose }) {
    expose({})
    // `asking`: 'new', or the passkey to take away.
    const data = reactive({ keys: null, asking: null, name: '', password: '', busy: false, problem: '' })
    const works = passkeysWork()
    const load = () =>
      attempt(async () => {
        data.keys = await (props.user ? api.passkeysOf(props.user) : api.passkeys())
      })
    const start = (what) => Object.assign(data, { asking: what, name: '', password: '', problem: '' })
    const submit = () =>
      submitForm(data, async () => {
        if (data.asking === 'new') {
          const keys = await makePasskey(session.user, data.password, data.name.trim())
          Object.assign(data, { keys })
          notify(t('Passkey made: log in with it from now on if you like'), 'ok')
        } else {
          await api.removePasskey(data.asking.id, data.password)
          notify(t('Passkey taken away'), 'ok')
          await load()
        }
        start(null)
      })
    const moment = (text) => formatValue(text, { type: 'datetime' }, 'minute')
    onMounted(load)
    return { data, works, start, submit, moment, staggerOf, t }
  },
}
</script>

<template>
  <div v-if="data.keys" class="two">
    <p v-if="!user" class="muted">{{ works ? t('Log in with your finger, face or PIN instead of a password. The key stays on your device.') : t('Passkeys need an encrypted page reached by a name, not a number.') }}</p>
    <p v-if="!data.keys.length" class="muted">{{ t('No passkeys.') }}</p>
    <ul v-else class="keys">
      <li v-for="(key, at) in data.keys" :key="key.id" class="keys-row" :style="{'--i': staggerOf(at)}">
        <span class="keys-name">{{ key.name }}</span>
        <span class="muted">{{ key.host }}, {{ key.last_used ? t('last used {0}', moment(key.last_used)) : t('not used yet') }}</span>
        <button class="btn danger quiet" type="button" :disabled="data.busy" @click="start(key)">{{ t('Take away') }}</button>
      </li>
    </ul>
    <form v-if="data.asking" class="two-step" @submit.prevent="submit">
      <p v-if="data.asking !== 'new'">{{ t('Take away "{0}"? It no longer logs anyone in.', data.asking.name) }}</p>
      <label v-else class="entry-field">
        <span>{{ t('What to call it') }}</span>
        <input v-model="data.name" v-focus class="f-input" name="passkey-name" type="text" maxlength="100" :placeholder="t('My phone')" required>
      </label>
      <label class="entry-field">
        <span>{{ t('Your own password') }}</span>
        <input v-model="data.password" class="f-input" name="passkey-password" type="password" autocomplete="current-password" required>
      </label>
      <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
      <div class="two-acts">
        <button class="btn" :class="data.asking === 'new' ? 'primary' : 'danger'" type="submit" :disabled="data.busy">{{ data.asking === 'new' ? t('Make a passkey') : t('Take away') }}</button>
        <button class="btn link" type="button" :disabled="data.busy" @click="start(null)">{{ t('Discard') }}</button>
      </div>
    </form>
    <button v-else-if="works && !user" class="btn" type="button" :disabled="data.busy" @click="start('new')">{{ t('Make a passkey') }}</button>
  </div>
</template>
