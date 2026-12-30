<script>
// Shown instead of everything else to somebody who has to set up two-factor login before they go on.
import { carryOn, logOut } from '../shared/store.js'
import TwoFactorSetUp from './TwoFactorSetUp.vue'
import { t } from '../shared/texts.js'

export default {
  name: 'TwoFactorFirst',
  components: { TwoFactorSetUp },

  setup(_props, { expose }) {
    expose({})
    return { carryOn, logOut, t }
  },
}
</script>

<template>
  <div class="entry">
    <h1 class="entry-title">{{ t('Set up two-factor login') }}</h1>
    <p class="entry-hint">{{ t('Your login here needs a code from your phone after the password. You need a free app for it, such as Google Authenticator or Microsoft Authenticator.') }}</p>
    <TwoFactorSetUp @done="carryOn" />
    <button class="btn entry-leave link" type="button" @click="logOut">{{ t('Log out') }}</button>
  </div>
</template>
