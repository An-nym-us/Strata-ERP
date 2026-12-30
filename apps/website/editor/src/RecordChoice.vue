<script>
// Which records of an app a piece shows: products, a category. They are found by typing, and only those somebody may see
// themselves; what visitors may see of them is the app's to look at when it draws the piece.
import { computed } from 'vue'
import { StudioIcon, nameOf, rememberName, t, useMatches } from 'studio-kit'

export default {
  name: 'RecordChoice',
  components: { StudioIcon },
  props: { label: String, hint: { type: String, default: '' }, model: String, many: Boolean, modelValue: { type: [Array, Number], default: null } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const MOST = 40 // the server takes no more (BroughtKinds.cpp)
    const ids = computed(() => (props.many ? props.modelValue || [] : [props.modelValue].filter(Boolean)))
    const { state, show, hide, move, enter, escape, ask } = useMatches(() => props.model, () => ids.value)
    const add = ([id, name]) => {
      rememberName(props.model, id, name)
      emit('update:modelValue', props.many ? [...ids.value, id] : id)
      state.typed = ''
      state.open = props.many
      if (props.many) {
        ask()
      }
    }
    const remove = (id) => emit('update:modelValue', props.many ? ids.value.filter((one) => one !== id) : 0)
    const type = (event) => {
      state.typed = event.target.value
      show()
    }
    const invitation = computed(() => {
      if (!ids.value.length) {
        return t('Find by name')
      }
      return props.many ? t('Find another one') : t('Find another one in its place')
    })
    const isFull = computed(() => ids.value.length >= MOST)
    return { ids, state, invitation, isFull, show, hide, move, add, remove, type, enter: (event) => enter(event, add), escape, called: (id) => nameOf(props.model, id), t }
  },
}
</script>

<template>
  <div class="st-row ws-records"><span class="st-label">{{ label }}</span>
    <ul v-if="ids.length"><li v-for="id in ids" :key="id"><span>{{ called(id) }}</span><button type="button" :title="t('Remove')" :aria-label="t('Remove {0}', called(id))" @click="remove(id)"><StudioIcon name="x" :size="14" /></button></li></ul>
    <input v-if="!isFull" type="search" role="combobox" autocomplete="off" :aria-expanded="state.open" :aria-label="label" :value="state.typed" :placeholder="invitation" @focus="show" @input="type" @blur="hide" @keydown.down.prevent="move(1)" @keydown.up.prevent="move(-1)" @keydown.enter="enter" @keydown.esc="escape">
    <div v-if="state.open && state.found.length" class="ws-found" role="listbox"><button v-for="(pair, at) in state.found" :key="pair[0]" type="button" role="option" :aria-selected="at === state.at" :class="{on: at === state.at}" tabindex="-1" @mousedown.prevent="add(pair)">{{ pair[1] }}</button></div>
    <small v-if="hint">{{ hint }}</small></div>
</template>
