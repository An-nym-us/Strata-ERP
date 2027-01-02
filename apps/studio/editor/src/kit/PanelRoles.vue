<script>
// Who sees a thing: the roles it is kept to, by their keys, none for everybody; one is found by typing.
import { computed, ref } from 'vue'
import { t } from '@client/shared/texts.js'

import StudioIcon from './StudioIcon.vue'
import { finds } from './finding.js'

export default {
  name: 'PanelRoles',
  components: { StudioIcon },
  props: { modelValue: Array, roles: Array, hint: String }, // roles: all there are, [{ key, name }]
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    const find = ref('')
    const finder = ref(null)
    const offered = computed(() => (find.value.trim() ? props.roles.filter((role) => !props.modelValue.includes(role.key) && finds(find.value, role.name)).slice(0, 8) : []))
    const nameOf = (key) => props.roles.find((role) => role.key === key)?.name || key
    const give = (keys) => {
      find.value = ''
      emit('update:modelValue', keys)
    }
    expose({ focus: () => finder.value.focus() })
    return { find, finder, offered, nameOf, give, t }
  },
}
</script>

<template>
  <p v-if="hint && !modelValue.length" class="st-hint">{{ hint }}</p>
  <div class="st-chips"><button v-for="key in modelValue" :key="key" type="button" :title="t('Take this role away')" @click="give(modelValue.filter((one) => one !== key))">{{ nameOf(key) }}<StudioIcon name="x" :size="12" /></button></div>
  <label class="st-find"><StudioIcon name="search" /><input ref="finder" v-model="find" type="text" :placeholder="t('Find a role')"></label>
  <button v-for="role in offered" :key="role.key" type="button" class="st-choice" @click="give([...modelValue, role.key])"><StudioIcon name="plus" />{{ role.name }}</button>
</template>
