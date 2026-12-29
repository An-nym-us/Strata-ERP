<script>
// The dialog for removing a database for good: the name typed again, the warning, and the master
// password. Emits remove with { database, name, masterPassword }, where name is the typed confirmation.
import { computed, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'RemoveDatabaseDialog',
  directives: { focus },
  components: { DialogActions, DialogBox, PasswordField },
  props: { source: { type: String, required: true } },
  emits: ['remove', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const typed = ref('')
    const masterPassword = ref('')
    const clearSecrets = () => {
      masterPassword.value = ''
    }
    const matches = computed(() => typed.value === props.source)
    const ready = computed(() => matches.value && Boolean(masterPassword.value))
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('remove', { database: props.source, name: typed.value, masterPassword: masterPassword.value })
      clearSecrets()
    }
    onBeforeUnmount(clearSecrets)
    return { typed, masterPassword, ready, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Remove {0}?', source)" @close="close">
    <form id="remove-database-form" class="database-form" @submit.prevent="submit">
      <p class="database-danger"><b>{{ t('This cannot be undone.') }}</b></p>
      <p class="database-hint">{{ t('The database, its records and its files are gone for good.') }}</p>
      <p class="database-hint">{{ t('Files kept in a bucket are deleted from it at once. Backups made with a bucket hold no files: one brought back later comes without them.') }}</p>
      <label class="database-field">
        <span>{{ t('Type {0} again, letter for letter', source) }}</span>
        <input v-model="typed" v-focus class="f-input" name="database-remove-name" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" required>
      </label>
      <PasswordField v-model="masterPassword" :label="t('Master password')" name="master-password" autocomplete="current-password" required />
    </form>
    <template #foot><DialogActions form="remove-database-form" :label="t('Remove database')" :ready="ready" danger @cancel="close" /></template>
  </DialogBox>
</template>
