<script>
// The dialog for backing up one database: with its files or without, and with the master password.
// Emits backup with { database, files, masterPassword }.
import { computed, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'BackupDatabaseDialog',
  components: { DialogActions, DialogBox, PasswordField },
  props: { source: { type: String, required: true } },
  emits: ['backup', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const withFiles = ref(true)
    const masterPassword = ref('')
    const clearSecrets = () => {
      masterPassword.value = ''
    }
    const ready = computed(() => Boolean(masterPassword.value))
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('backup', { database: props.source, files: withFiles.value, masterPassword: masterPassword.value })
      clearSecrets()
    }
    onBeforeUnmount(clearSecrets)
    return { withFiles, masterPassword, ready, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Back up {0}', source)" @close="close">
    <form id="backup-database-form" class="database-form" @submit.prevent="submit">
      <fieldset class="database-choice">
        <legend>{{ t('With files or without') }}</legend>
        <div class="database-picks">
          <label class="database-pick"><input v-model="withFiles" type="radio" name="backup-files" :value="true"> {{ t('With files') }}</label>
          <label class="database-pick"><input v-model="withFiles" type="radio" name="backup-files" :value="false"> {{ t('Without files') }}</label>
        </div>
      </fieldset>
      <p class="database-hint">{{ t('A backup with files also holds the files of records.') }}</p>
      <PasswordField v-model="masterPassword" :label="t('Master password')" name="master-password" autocomplete="current-password" focus required />
    </form>
    <template #foot><DialogActions form="backup-database-form" :label="t('Back up')" :ready="ready" @cancel="close" /></template>
  </DialogBox>
</template>
