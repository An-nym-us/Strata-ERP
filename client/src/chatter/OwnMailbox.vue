<script>
// A person's own mailbox in their preferences: connected once the mail server lets them in, and from then on what they
// write to customers goes out from their own address. It is done at once, apart from the Save of the screen around it.
import { computed, onMounted, reactive, ref } from 'vue'

import { api } from '../server/api.js'
import { leaveFor } from './sign-in.js'
import { attempt, notify, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'

export default {
  name: 'OwnMailbox',
  directives: { focus },

  setup(_props, { expose }) {
    expose({})
    const own = ref(null) // { mailbox: { server, host, email, problem } or null, servers: [{ id, name, provider, host }] }
    const opened = ref(false)
    const busy = ref(false)
    const given = reactive({ server: 0, email: '', login: '', password: '' })
    const chosen = computed(() => own.value?.servers.find((one) => one.id === given.server))
    const ask = (method, args = []) => api.call('mail.mailbox', [], method, args)
    const read = async () => {
      own.value = JSON.parse(await ask('own_mailbox'))
      given.server = (chosen.value || own.value.servers[0])?.id || 0
    }
    onMounted(() => attempt(read))
    const connect = async () => {
      busy.value = true
      await attempt(async () => {
        await ask('connect_mailbox', [given.server, given.email, given.login, given.password, chosen.value?.host || ''])
        Object.assign(given, { login: '', password: '' })
        opened.value = false
        await read()
        notify(t('Connected. What you write to customers goes out from {0}.', own.value.mailbox.email), 'ok')
      })
      if (opened.value) {
        await attempt(read) // it did not work: the server may be another one by now, and is shown as it is
      }
      busy.value = false
    }
    // At a provider's own page, from where the person comes back to this one (App.vue).
    const signIn = async () => {
      busy.value = true
      await attempt(async () => leaveFor(await ask('begin_sign_in', [given.server])))
      busy.value = false
    }
    const provider = computed(() => chosen.value?.provider || '')
    const disconnect = async () => {
      if (await sure(t('Disconnect {0}? What you write to customers goes out from the company’s address then.', own.value.mailbox.email), t('Disconnect'))) {
        await attempt(async () => {
          await ask('disconnect_mailbox')
          await read()
        })
      }
    }
    return { own, opened, busy, given, chosen, provider, connect, signIn, disconnect, t }
  },
}
</script>

<template>
  <div v-if="own" class="own-mailbox">
    <div v-if="own.mailbox" class="setting-now" :class="{bad: own.mailbox.problem}">
      <span class="setting-now-mark" aria-hidden="true">{{ own.mailbox.problem ? '!' : '✓' }}</span>
      <span><b>{{ own.mailbox.email }}</b> <small class="muted">{{ own.mailbox.server }}, {{ own.mailbox.host }}</small><span v-if="own.mailbox.problem" class="setting-now-problem">{{ own.mailbox.problem }}</span></span>
      <button class="btn link" type="button" @click="opened = !opened">{{ t('Change') }}</button>
      <button class="btn link" type="button" @click="disconnect">{{ t('Disconnect') }}</button>
    </div>
    <p v-else-if="!own.servers.length" class="muted">{{ t('No mail server is open for own mailboxes. Whoever looks after the settings can open one under Settings, Mail Servers.') }}</p>
    <button v-else-if="!opened" class="btn" type="button" @click="opened = true">{{ t('Connect my mailbox') }}</button>
    <form v-if="opened && own.servers.length" class="setting-form" @submit.prevent="connect">
      <label v-if="own.servers.length > 1">{{ t('Server') }}<select v-model="given.server" class="f-input"><option v-for="one in own.servers" :key="one.id" :value="one.id">{{ one.name }}</option></select></label>
      <template v-if="!provider">
        <label>{{ t('Email address') }}<input v-model="given.email" v-focus class="f-input" type="email" autocomplete="off" required></label>
        <label>{{ t('Login') }}<input v-model="given.login" class="f-input" type="text" autocomplete="off" :placeholder="t('The address, unless yours is another')"></label>
        <label>{{ t('Password of the mailbox') }}<input v-model="given.password" class="f-input" type="password" autocomplete="new-password"></label>
        <p class="muted">{{ t('Your password is sent to {0} and to no other server.', chosen?.host || '') }}</p>
        <p class="muted">{{ t('Some providers ask for an app password here, which you make in your account there. It is kept sealed and never shown.') }}</p>
      </template>
      <p v-else class="muted">{{ t('You sign in on a page of {0}, which asks whether Strata may use your mailbox. Strata never sees your password.', provider) }}</p>
      <div><button v-if="provider" class="btn primary" type="button" :disabled="busy" @click="signIn">{{ t('Sign in with {0}', provider) }}</button><button v-else class="btn primary" type="submit" :disabled="busy">{{ busy ? t('Trying it...') : t('Connect') }}</button> <button class="btn" type="button" @click="opened = false">{{ t('Cancel') }}</button></div>
    </form>
  </div>
</template>
