<script>
// Two-factor login as it stands for one person, and what was lately done to the way they log in. On their own account
// they switch it on, make new backup codes, and switch it off; with `user` it is another's, for
// whoever manages users: they can only switch it off, for someone whose phone is lost. Each asks for one's own password.
import { onMounted, reactive } from 'vue'

import { api } from '../server/api.js'
import { formatValue } from '../shared/format.js'
import { attempt, notify } from '../shared/store.js'
import { submitForm } from '../shared/submit-form.js'
import { t } from '../shared/texts.js'
import ShownOnce from '../shared/ShownOnce.vue'
import { DONE_BY_NOBODY, HISTORY_SENTENCES } from './history.js'
import TwoFactorSetUp from './TwoFactorSetUp.vue'
import { focus } from '../shared/focus.js'

export default {
  name: 'TwoFactor',
  directives: { focus },
  components: { ShownOnce, TwoFactorSetUp },
  props: { user: { type: Number, default: 0 } },

  setup(props, { expose }) {
    expose({})
    const data = reactive({ state: null, asking: '', password: '', codes: [], busy: false, problem: '' })
    const load = () =>
      attempt(async () => {
        data.state = await (props.user ? api.twoFactorOf(props.user) : api.twoFactor())
      })
    // Opens the password line for 'off' or 'codes', or the set-up.
    const start = (what) => Object.assign(data, { asking: what, password: '', codes: [], problem: '' })
    const done = async () => {
      start('')
      await load()
    }
    const submit = () =>
      submitForm(data, async () => {
        if (data.asking === 'off') {
          await api.endTwoFactor(data.password, props.user)
          notify(t('Two-factor login is off'), 'ok')
          await done()
        } else {
          const { codes } = await api.newCodes(data.password)
          await done()
          Object.assign(data, { codes })
        }
      })
    const said = (one) => {
      const what = t(HISTORY_SENTENCES[one.what] || one.what)
      return one.own || DONE_BY_NOBODY.has(one.what) ? what : t('{0} by {1}', what, one.by || (one.at_server ? t('whoever runs the server') : t('somebody who manages users')))
    }
    const moment = (text) => formatValue(text, { type: 'datetime' }, 'minute')
    onMounted(load)
    return { data, start, done, submit, said, moment, t }
  },
}
</script>

<template>
  <div v-if="data.state" class="two">
    <p v-if="data.asking !== 'on'">
      <span class="two-state" :class="{on: data.state.on}">{{ data.state.on ? t('On') : t('Off') }}</span>
      <span class="muted">{{ data.state.on ? t('After the password, Strata asks for a code from the phone. Backup codes left: {0}.', data.state.codes_left) : user ? t('The password alone lets this person in.') : t('Now your password alone lets you in. Switch this on and Strata also asks for a code from your phone, so a stolen password is not enough.') }}</span>
    </p>
    <div v-if="!data.asking" class="two-acts">
      <button v-if="!data.state.on && !user" class="btn" type="button" :disabled="data.busy" @click="start('on')">{{ t('Switch on') }}</button>
      <button v-if="data.state.on && !user" class="btn" type="button" :disabled="data.busy" @click="start('codes')">{{ t('New backup codes') }}</button>
      <button v-if="data.state.on" class="btn danger quiet" type="button" :disabled="data.busy" @click="start('off')">{{ t('Switch off') }}</button>
    </div>
    <TwoFactorSetUp v-else-if="data.asking === 'on'" @done="done" />
    <form v-else class="two-step" @submit.prevent="submit">
      <label class="entry-field">
        <span>{{ t('Your own password') }}</span>
        <input v-model="data.password" v-focus class="f-input" name="two-own" type="password" autocomplete="current-password" required>
      </label>
      <p v-if="data.problem" class="entry-problem" role="alert">{{ data.problem }}</p>
      <div class="two-acts">
        <button class="btn" :class="data.asking === 'off' ? 'danger' : 'primary'" type="submit" :disabled="data.busy">{{ data.asking === 'off' ? t('Switch off') : t('Make new codes') }}</button>
        <button class="btn link" type="button" :disabled="data.busy" @click="start('')">{{ t('Discard') }}</button>
      </div>
    </form>
    <ShownOnce v-if="data.codes.length" class="two-codes" :text="data.codes.join('\n')" :hint="t('Save these new backup codes. The old ones no longer work. You will not see these again.')" />
    <ul v-if="data.state.lately.length" class="keys two-lately">
      <li v-for="(one, at) in data.state.lately" :key="at" class="keys-row" :class="{'two-alarm': one.what === 'codes_wrong'}">
        <span class="keys-name">{{ said(one) }}</span>
        <span class="muted">{{ moment(one.when) }}</span>
      </li>
    </ul>
  </div>
</template>
