<script>
// A part of the panel under a heading, which folds away; `folded` for one that few people need, `note` for what is to be known
// of it while it is. `update:folded` is said when a person folds or opens it.
export default {
  name: 'PanelPart',
  props: { title: String, folded: Boolean, note: { type: String, default: '' } },
  emits: ['update:folded'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <details class="st-part" :open="!folded" @toggle="$emit('update:folded', !$event.target.open)"><summary>{{ title }}<small v-if="note">{{ note }}</small></summary><div class="st-part-body"><slot /></div></details>
</template>
