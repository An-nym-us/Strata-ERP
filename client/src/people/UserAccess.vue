<script>
// On a user's form (`<widget name="user_access"/>`), for whoever manages users: change the user's
// password (typed, or made up by the server and shown once), see or take away their API keys,
// switch their two-factor login off, take away their passkeys, stop their AI agents, and end their logins.
// Another e-mail address of the user is confirmed here, before links to choose a password go to it.
// On their own form the person gets the screen everyone changes their own password on.
// The server asks for the giver's own password and decides who may do any of it.
import { computed, inject, onMounted, reactive } from 'vue'

import { api, session } from '../server/api.js'
import { attempt, notify, startPasswordChange, sure } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import AgentList from '../agents/AgentList.vue'
import KeyList from './KeyList.vue'
import LoginList from './LoginList.vue'
import PasskeyList from './PasskeyList.vue'
import ShownOnce from '../shared/ShownOnce.vue'
import TwoFactor from './TwoFactor.vue'
import { leastPasswordLength } from './passwords.js'

export default {
  name: 'UserAccess',
  components: { AgentList, KeyList, LoginList, PasskeyList, ShownOnce, TwoFactor },

  setup(_props, { expose }) {
    expose({})
    const form = inject('form')
    const self = computed(() => Boolean(session.user) && session.user.uid === form.id)
    const changeOwn = () => startPasswordChange()
    // how: 'made' up by the server, 'typed' here, or a 'link' for them to choose their own; sent: where the link was mailed;
    // isLink: what is shown is a link, whatever was chosen for the next time since
    const give = reactive({ how: 'made', fresh: '', own: '', busy: false, problem: '', made: '', isLink: false, sent: '', done: false })
    const data = reactive({ keys: [], logins: [] })
    const loadKeys = () =>
      attempt(async () => {
        data.keys = await api.keysOf(form.id)
        data.logins = await api.loginsOf(form.id)
      })
    const endLogin = async (login) => {
      await attempt(async () => {
        await api.endLogin(login.id)
        notify(login.ended ? t('Trusted no longer') : t('Logged out there'), 'ok')
      })
      await loadKeys()
    }
    // Either gives what is to be shown: the link or where it went, or the password the server made up.
    const sendLink = async () => {
      const got = await api.makePasswordLink(form.id, give.own)
      return { isLink: true, sent: got.sent || '', made: got.key ? `${location.origin}${location.pathname}#/password/${got.key}` : '' }
    }
    const setPassword = async () => {
      const got = await api.givePassword(form.id, give.own, give.how === 'made' ? null : give.fresh)
      return { isLink: false, made: got.password || '' }
    }
    const submit = async () => {
      Object.assign(give, { problem: '', made: '', sent: '', done: false })
      if (give.how === 'typed' && give.fresh.length < leastPasswordLength()) {
        give.problem = t('{0} characters or more.', leastPasswordLength())
        return
      }
      await submitForm(give, async () => Object.assign(give, await (give.how === 'link' ? sendLink() : setPassword()), { done: true, fresh: '', own: '' }))
    }
    // The address goes along as it was shown: it may be changed once more while the password is typed.
    const address = reactive({ own: '', busy: false, problem: '' })
    const confirmAddress = () =>
      submitForm(address, async () => {
        try {
          await api.confirmAddress(form.id, form.values.email || '', address.own)
          notify(t('Address confirmed'), 'ok')
          await form.refresh()
        } finally {
          Object.assign(address, { own: '' })
        }
      })
    const revoke = async (key) => {
      if (!(await sure(t('Revoke the key "{0}"? Whatever uses it stops working.', key.name), t('Revoke'), true))) {
        return
      }
      await attempt(async () => {
        await api.revokeKey(key.id)
        notify(t('Key revoked'), 'ok')
      })
      await loadKeys()
    }
    onMounted(() => (form.id ? loadKeys() : null))
    return { form, self, changeOwn, give, data, submit, address, confirmAddress, revoke, endLogin, t }
  },
}
</script>

<template>
  <p v-if="!form.id" class="muted">{{ t('Save the user first.') }}</p>
  <div v-else class="access">
    <form v-if="form.values.email_awaits_confirmation" class="access-part address-awaits" @submit.prevent="confirmAddress">
      <div class="f-separator">{{ t('E-mail address awaits confirmation') }}</div>
      <p class="muted">{{ t('It was changed to {0}. Letters from Strata, links to choose a password too, go to {1} until you confirm the new one. Do it only if you know that the address is the user\'s.', form.values.email || t('nobody'), form.values.email_until_confirmed || t('nobody')) }}</p>
      <div class="access-fields g-leaf">
        <label class="f-label required" for="address-own">{{ t('Your password') }}</label>
        <div class="f-value"><input id="address-own" v-model="address.own" class="f-input" type="password" autocomplete="current-password" required @input="address.problem = ''"></div>
      </div>
      <p v-if="address.problem" class="entry-problem" role="alert">{{ address.problem }}</p>
      <button class="btn primary" type="submit" :disabled="address.busy">{{ t('Confirm the new address') }}</button>
    </form>
    <div v-if="self" class="access-part">
      <div class="f-separator">{{ t('Change password') }}</div>
      <button class="btn primary" type="button" @click="changeOwn">{{ t('Change password') }}</button>
    </div>
    <form v-else class="access-part" @submit.prevent="submit">
      <div class="f-separator">{{ t('Change password') }}</div>
      <p class="muted">{{ give.how === 'link' ? t('They choose their own with the link, which works once, for a day.') : t('They choose their own at the next login.') }}</p>
      <label class="access-choice"><input v-model="give.how" type="radio" value="made" name="give-how"> {{ t('Make one up') }}</label>
      <label class="access-choice"><input v-model="give.how" type="radio" value="typed" name="give-how"> {{ t('Type one') }}</label>
      <label class="access-choice"><input v-model="give.how" type="radio" value="link" name="give-how"> {{ t('Send a link to choose one') }}</label>
      <div class="access-fields g-leaf">
        <template v-if="give.how === 'typed'">
          <label class="f-label" for="give-fresh">{{ t('Their new password') }}</label>
          <div class="f-value"><input id="give-fresh" v-model="give.fresh" class="f-input" type="password" autocomplete="new-password" @input="give.problem = ''"></div>
        </template>
        <label class="f-label required" for="give-own">{{ t('Your password') }}</label>
        <div class="f-value">
          <input id="give-own" v-model="give.own" class="f-input" type="password" autocomplete="current-password" required aria-describedby="give-own-why" @input="give.problem = ''">
          <small id="give-own-why" class="access-why muted">{{ t('Not theirs: the one you log in with, so that only you can change who gets in.') }}</small>
        </div>
      </div>
      <p v-if="give.problem" class="entry-problem" role="alert">{{ give.problem }}</p>
      <button class="btn primary" type="submit" :disabled="give.busy">{{ give.how === 'link' ? t('Make the link') : t('Change password') }}</button>
      <span v-if="give.done && give.sent" class="saved-tick" role="status">✓ {{ t('Link on its way to {0}', give.sent) }}</span>
      <span v-else-if="give.done && !give.made" class="saved-tick" role="status">✓ {{ t('Password changed') }}</span>
      <ShownOnce v-if="give.made" :text="give.made" :hint="give.isLink ? t('No email can go out from here: pass this link on now. It is shown this once.') : t('Pass this on now. It is shown this once.')" />
    </form>
    <div class="access-part">
      <div class="f-separator">{{ t('Two-factor login') }}</div>
      <TwoFactor :user="self ? 0 : form.id" />
    </div>
    <div class="access-part">
      <div class="f-separator">{{ t('Passkeys') }}</div>
      <PasskeyList :user="self ? 0 : form.id" />
    </div>
    <div class="access-part">
      <div class="f-separator">{{ t('AI agents') }}</div>
      <AgentList :user="self ? 0 : form.id" />
    </div>
    <div class="access-part">
      <div class="f-separator">{{ t('API keys of this user') }}</div>
      <KeyList :keys="data.keys" @revoke="revoke" />
    </div>
    <div class="access-part">
      <div class="f-separator">{{ t('Where this user is logged in') }}</div>
      <LoginList :logins="data.logins" @end="endLogin" />
    </div>
  </div>
</template>
