<script>
// A part of the panel under a heading, which folds away; `folded` for one that few people need.
export default {
  name: 'PanelPart',
  props: { title: String, folded: Boolean },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <details class="st-part" :open="!folded"><summary>{{ title }}</summary><div class="st-part-body"><slot /></div></details>
</template>
