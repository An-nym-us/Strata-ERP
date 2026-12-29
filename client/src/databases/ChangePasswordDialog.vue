<script>
// The dialog for changing the master password: the one now, and the new one twice.
// Emits changePassword with { current, password }.
import { computed, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'ChangePasswordDialog',
  components: { DialogActions, DialogBox, PasswordField },
  emits: ['changePassword', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const current = ref('')
    const fresh = ref('')
    const again = ref('')
    const clearSecrets = () => {
      current.value = ''
      fresh.value = ''
      again.value = ''
    }
    const passwordsDiffer = computed(() => again.value.length > 0 && fresh.value !== again.value)
    const ready = computed(() => Boolean(current.value) && Boolean(fresh.value) && fresh.value === again.value)
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('changePassword', { current: current.value, password: fresh.value })
      clearSecrets()
    }
    onBeforeUnmount(clearSecrets)
    return { current, fresh, again, passwordsDiffer, ready, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Change master password')" @close="close">
    <form id="change-master-password-form" class="database-form" @submit.prevent="submit">
      <p class="database-hint">{{ t('The master password guards the database manager. It is not the password of any person who logs in.') }}</p>
      <PasswordField v-model="current" :label="t('Master password now')" name="master-password-now" autocomplete="current-password" focus required />
      <PasswordField v-model="fresh" :label="t('New master password')" name="new-master-password" autocomplete="new-password" required />
      <PasswordField v-model="again" :label="t('New master password, again')" name="new-master-password-again" autocomplete="new-password" required />
      <p v-if="passwordsDiffer" class="database-problem" role="alert">{{ t('The two new passwords are not the same.') }}</p>
    </form>
    <template #foot><DialogActions form="change-master-password-form" :label="t('Change master password')" :ready="ready" @cancel="close" /></template>
  </DialogBox>
</template>
