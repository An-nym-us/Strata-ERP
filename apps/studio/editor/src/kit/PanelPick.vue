<script>
// One choice of a few, as buttons side by side, or of many as a list. `choices`: [[value, words, icon], ...];
// `hint`: what is to be known about the one that is chosen.
import StudioIcon from './StudioIcon.vue'

export default {
  name: 'PanelPick',
  components: { StudioIcon },
  props: { label: String, modelValue: [String, Number], choices: Array, listed: Boolean, hint: { type: String, default: '' } },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <div class="st-row"><span class="st-label">{{ label }}</span>
    <select v-if="listed" :value="modelValue" :aria-label="label" @change="$emit('update:modelValue', $event.target.value)">
      <option v-for="[value, words] in choices" :key="value" :value="value">{{ words }}</option>
    </select>
    <div v-else class="st-choices" role="group" :aria-label="label">
      <button v-for="[value, words, icon] in choices" :key="value" type="button" :class="{on: value === modelValue}" :aria-pressed="value === modelValue" :title="words" @click="$emit('update:modelValue', value)">
        <StudioIcon v-if="icon" :name="icon" /><template v-else>{{ words }}</template>
      </button>
    </div>
    <small v-if="hint">{{ hint }}</small></div>
</template>
