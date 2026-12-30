<script>
// The dialog for copying a database: the suggested new name, which may be changed, whether the copy is silent, and
// the master password. Emits duplicate with { database, name, silent, masterPassword }.
import { computed, onBeforeMount, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { suggestedCopyName, whyNoName } from './database-names.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'DuplicateDatabaseDialog',
  directives: { focus },
  components: { DialogActions, DialogBox, PasswordField },

  props: {
    source: { type: String, required: true },
    taken: { type: Array, default: () => [] },
  },

  emits: ['duplicate', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const name = ref('')
    onBeforeMount(() => (name.value = suggestedCopyName(props.source, props.taken))) // from then on it is the person's
    const silent = ref(true)
    const masterPassword = ref('')
    const clearSecrets = () => {
      masterPassword.value = ''
    }
    const nameProblem = computed(() => whyNoName(name.value, props.taken))
    const ready = computed(() => !nameProblem.value && Boolean(masterPassword.value))
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('duplicate', { database: props.source, name: name.value, silent: silent.value, masterPassword: masterPassword.value })
      clearSecrets()
    }
    onBeforeUnmount(clearSecrets)
    return { name, silent, masterPassword, nameProblem, ready, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Duplicate {0}', source)" @close="close">
    <form id="duplicate-database-form" class="database-form" @submit.prevent="submit">
      <label class="database-field">
        <span>{{ t('New database name') }}</span>
        <input v-model="name" v-focus class="f-input" name="database-copy-name" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" required>
      </label>
      <p v-if="nameProblem" class="database-problem" role="alert">{{ t(nameProblem) }}</p>
      <label class="database-pick"><input v-model="silent" type="checkbox" name="silent-copy"> {{ t('A silent copy') }}</label>
      <p class="database-hint">{{ t('It sends no mail, fetches none and starts no scheduled actions, so that nobody outside hears from both.') }}</p>
      <p class="database-hint">{{ t('Nobody can work in {0} while its records are copied.', source) }}</p>
      <PasswordField v-model="masterPassword" :label="t('Master password')" name="master-password" autocomplete="current-password" required />
    </form>
    <template #foot><DialogActions form="duplicate-database-form" :label="t('Duplicate')" :ready="ready" @cancel="close" /></template>
  </DialogBox>
</template>
