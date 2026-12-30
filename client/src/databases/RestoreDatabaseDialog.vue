<script>
// The dialog for restoring a backup: the chosen file, the new name, whether it is a copy or the same
// one moved, whether a copy is silent, and the master password. Emits restore with { file, name, copy, silent, masterPassword }.
import { computed, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { whyNoName } from './database-names.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'RestoreDatabaseDialog',
  directives: { focus },
  components: { DialogActions, DialogBox, PasswordField },
  props: { taken: { type: Array, default: () => [] } },
  emits: ['restore', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const file = ref(null)
    const name = ref('')
    const copy = ref(true)
    const silent = ref(true)
    const masterPassword = ref('')
    const clearSecrets = () => {
      masterPassword.value = ''
    }
    const nameProblem = computed(() => (name.value ? whyNoName(name.value, props.taken) : ''))
    const ready = computed(() => Boolean(file.value) && !whyNoName(name.value, props.taken) && Boolean(masterPassword.value))
    const pickFile = (event) => {
      file.value = event.target.files[0] || null
    }
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('restore', { file: file.value, name: name.value, copy: copy.value, silent: copy.value && silent.value, masterPassword: masterPassword.value })
      clearSecrets()
    }
    onBeforeUnmount(clearSecrets)
    return { name, copy, silent, masterPassword, nameProblem, ready, pickFile, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Restore a database')" @close="close">
    <form id="restore-database-form" class="database-form" @submit.prevent="submit">
      <label class="database-field">
        <span>{{ t('Backup file') }}</span>
        <input v-focus class="database-file f-input" type="file" name="backup-file" required @change="pickFile">
      </label>
      <label class="database-field">
        <span>{{ t('Database name') }}</span>
        <input v-model="name" class="f-input" name="restored-database-name" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" required>
      </label>
      <p v-if="nameProblem" class="database-problem" role="alert">{{ t(nameProblem) }}</p>
      <fieldset class="database-choice">
        <legend>{{ t('What this restore is') }}</legend>
        <div class="database-picks">
          <label class="database-pick"><input v-model="copy" type="radio" name="restore-kind" :value="true"> {{ t('This is a copy') }}</label>
          <label class="database-pick"><input v-model="copy" type="radio" name="restore-kind" :value="false"> {{ t('This is the same one moved') }}</label>
        </div>
      </fieldset>
      <template v-if="copy">
        <label class="database-pick"><input v-model="silent" type="checkbox" name="silent-copy"> {{ t('A silent copy') }}</label>
        <p class="database-hint">{{ t('It sends no mail, fetches none and starts no scheduled actions, so that nobody outside hears from both.') }}</p>
      </template>
      <p class="database-hint">{{ t('Only bring back a backup you trust: what is in it can reach everything the database user of this server may.') }}</p>
      <PasswordField v-model="masterPassword" :label="t('Master password')" name="master-password" autocomplete="current-password" required />
    </form>
    <template #foot><DialogActions form="restore-database-form" :label="t('Restore database')" :ready="ready" @cancel="close" /></template>
  </DialogBox>
</template>
