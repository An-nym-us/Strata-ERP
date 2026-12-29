<script>
// "My account", for everyone: choose a new password, see where links to choose one go while a new address is not confirmed, switch two-factor login on or off, make passkeys, see where one is
// logged in and end it, the AI agents that work for the person, and their own API keys for scripts (make one, shown once; take one away). Making a key asks for the password again.
import { onMounted, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { endOfDay } from '../server/moments.js'
import { attempt, forgetPictures, notify, startPasswordChange, sure } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import AgentList from '../agents/AgentList.vue'
import KeyList from './KeyList.vue'
import LoginList from './LoginList.vue'
import PasskeyList from './PasskeyList.vue'
import ShownOnce from '../shared/ShownOnce.vue'
import TwoFactor from './TwoFactor.vue'
import PictureField from '../files/PictureField.vue'

export default {
  name: 'AccountScreen',
  components: { AgentList, KeyList, LoginList, PasskeyList, PictureField, ShownOnce, TwoFactor },

  setup(_props, { expose }) {
    expose({})
    const data = reactive({ keys: [], logins: [], picture: null, pictured: false, name: '', until: '', password: '', busy: false, problem: '', made: '', madeId: 0, address: {} })
    const loadKeys = () =>
      attempt(async () => {
        data.keys = await api.keys()
      })
    const loadLogins = () =>
      attempt(async () => {
        data.logins = await api.logins()
      })
    const loadAddress = () =>
      attempt(async () => {
        data.address = await api.ownAddress()
      })
    // Ends one login, or without one every other than this.
    const endLogin = async (login) => {
      await attempt(async () => {
        await (login ? api.endLogin(login.id) : api.endOtherLogins())
        notify(login?.ended ? t('Trusted no longer') : t('Logged out there'), 'ok')
      })
      await loadLogins()
    }
    const make = async () => {
      data.problem = ''
      data.made = ''
      if (!data.name.trim()) {
        data.problem = t('Give the key a name first.')
        return
      }
      await submitForm(data, async () => {
        const got = await api.makeKey(data.name.trim(), data.password, data.until ? endOfDay(data.until) : '')
        Object.assign(data, { made: got.key, madeId: got.id, name: '', until: '', password: '' })
        await loadKeys()
      })
    }
    const revoke = async (key) => {
      if (!(await sure(t('Revoke the key "{0}"? Whatever uses it stops working.', key.name), t('Revoke'), true))) {
        return
      }
      await attempt(async () => {
        await api.revokeKey(key.id)
        notify(t('Key revoked'), 'ok')
        if (key.id === data.madeId) {
          data.made = '' // the key just shown is gone: it is not left on screen to be copied
        }
      })
      await loadKeys()
    }
    const loadPicture = async () => {
      try {
        // asked once: only the person themselves changes it
        data.picture = (await api.model('res.users', 'read', { ids: [session.user.uid], fields: ['image_1920'] })).records[0].image_1920
        data.pictured = true
      } catch {
        data.pictured = false // somebody without any role sees no people, not even their own picture
      }
    }
    const changePicture = async (file) => {
      await attempt(() => api.call('res.users', [], 'change_own_picture', [file && file.id]))
      forgetPictures('res.users')
      await loadPicture()
    }
    onMounted(() => Promise.all([loadKeys(), loadLogins(), loadPicture(), loadAddress()]))
    return { data, session, changePicture, make, revoke, endLogin, startPasswordChange, t }
  },
}
</script>

<template>
  <div class="account form-page">
    <div class="cp"><div class="cp-left"><h1 class="title">{{ t('My account') }}</h1></div></div>
    <div class="form-body">
      <div class="f-sheet">
        <div class="f-separator">{{ session.user.name }}</div>
        <div class="own-picture"><PictureField v-if="data.pictured" round :model-value="data.picture" :label="session.user.name" @update:model-value="changePicture" /><p class="muted">{{ session.user.login }}</p></div>
        <p v-if="data.address.until !== undefined" class="address-until muted" role="status">{{ data.address.until ? t('Your new e-mail address is not confirmed yet: letters, a link to choose a password too, still go to {0}. Ask whoever manages the users to confirm the new one.', data.address.until) : t('Your new e-mail address is not confirmed yet: no letter, nor a link to choose a password, can reach you. Ask whoever manages the users to confirm it.') }}</p>
        <button class="btn" type="button" @click="startPasswordChange">{{ t('Choose a new password') }}</button>
        <div class="account-gap f-separator">{{ t('Two-factor login') }}</div>
        <TwoFactor />
        <div class="account-gap f-separator">{{ t('Passkeys') }}</div>
        <PasskeyList />
        <div class="account-gap f-separator">{{ t('Where you are logged in') }}</div>
        <LoginList :logins="data.logins" @end="endLogin" />
        <button v-if="data.logins.length > 1" class="btn" type="button" @click="endLogin(null)">{{ t('Log out everywhere else') }}</button>
        <div class="account-gap f-separator">{{ t('AI agents') }}</div>
        <AgentList />
        <div class="account-gap f-separator">{{ t('Your API keys, for scripts') }}</div>
        <KeyList :keys="data.keys" @revoke="revoke" />
        <form class="account-make" @submit.prevent="make">
          <div class="g-leaf">
            <label class="f-label required" for="key-name">{{ t('Name of a new key') }}</label>
            <div class="f-value"><input id="key-name" v-model="data.name" class="f-input" type="text" :placeholder="t('Nightly stock sync')" @input="data.problem = ''"></div>
            <label class="f-label" for="key-until">{{ t('Works until') }}</label>
            <div class="f-value"><input id="key-until" v-model="data.until" class="f-input" type="date"></div>
            <label class="f-label required" for="key-password">{{ t('Your password') }}</label>
            <div class="f-value"><input id="key-password" v-model="data.password" class="f-input" type="password" autocomplete="current-password" required @input="data.problem = ''"></div>
          </div>
          <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
          <button class="btn primary" type="submit" :disabled="data.busy">{{ t('Make a key') }}</button>
        </form>
        <ShownOnce v-if="data.made" :text="data.made" :hint="t('Copy the key now. It is shown this once.')" />
      </div>
    </div>
  </div>
</template>
