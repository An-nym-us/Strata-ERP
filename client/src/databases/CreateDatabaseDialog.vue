<script>
// The dialog for a new database: its name, the first administrator's login and password twice, and
// the master password. Emits create with { name, login, password, masterPassword }.
import { computed, onBeforeUnmount, ref } from 'vue'

import DialogActions from './DialogActions.vue'
import PasswordField from './PasswordField.vue'
import { whyNoName } from './database-names.js'
import { t } from '../shared/texts.js'
import { focus } from '../shared/focus.js'
import DialogBox from '../shared/DialogBox.vue'

export default {
  name: 'CreateDatabaseDialog',
  directives: { focus },
  components: { DialogActions, DialogBox, PasswordField },
  props: { taken: { type: Array, default: () => [] } },
  emits: ['create', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const name = ref('')
    const login = ref('')
    const password = ref('')
    const again = ref('')
    const masterPassword = ref('')
    const clearSecrets = () => {
      password.value = ''
      again.value = ''
      masterPassword.value = ''
    }
    const nameProblem = computed(() => (name.value ? whyNoName(name.value, props.taken) : ''))
    const passwordsDiffer = computed(() => again.value.length > 0 && password.value !== again.value)
    const ready = computed(
      () =>
        !whyNoName(name.value, props.taken) &&
        Boolean(login.value.trim()) &&
        Boolean(password.value) &&
        password.value === again.value &&
        Boolean(masterPassword.value),
    )
    const close = () => {
      clearSecrets()
      emit('close')
    }
    const submit = () => {
      if (!ready.value) {
        return
      }
      emit('create', {
        name: name.value,
        login: login.value.trim(),
        password: password.value,
        masterPassword: masterPassword.value,
      })
      masterPassword.value = ''
    }
    onBeforeUnmount(clearSecrets)
    return { name, login, password, again, masterPassword, nameProblem, passwordsDiffer, ready, close, submit, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Create a database')" @close="close">
    <form id="create-database-form" class="database-form" @submit.prevent="submit">
      <label class="database-field">
        <span>{{ t('Database name') }}</span>
        <input v-model="name" v-focus class="f-input" name="database-name" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" required>
      </label>
      <p class="database-hint">{{ t('1 to 63 letters, digits, dots, hyphens and underscores, beginning with a letter or a digit.') }}</p>
      <p v-if="nameProblem" class="database-problem" role="alert">{{ t(nameProblem) }}</p>
      <label class="database-field">
        <span>{{ t('Administrator login') }}</span>
        <input v-model="login" class="f-input" name="administrator-login" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" required>
      </label>
      <PasswordField v-model="password" :label="t('Administrator password')" name="administrator-password" autocomplete="new-password" required />
      <PasswordField v-model="again" :label="t('Administrator password, again')" name="administrator-password-again" autocomplete="new-password" required />
      <p v-if="passwordsDiffer" class="database-problem" role="alert">{{ t('The two passwords are not the same.') }}</p>
      <PasswordField v-model="masterPassword" :label="t('Master password')" name="master-password" autocomplete="current-password" required />
    </form>
    <template #foot><DialogActions form="create-database-form" :label="t('Create database')" :ready="ready" @cancel="close" /></template>
  </DialogBox>
</template>
