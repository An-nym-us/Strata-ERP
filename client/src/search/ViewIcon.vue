<script>
// The small picture of a kind of view, for the buttons that switch between them.
const SHAPES = {
  list: 'M2 3h12v2H2zM2 7h12v2H2zM2 11h12v2H2z',
  kanban: 'M2 2h3.4v12H2zM6.3 2h3.4v8H6.3zM10.6 2H14v5h-3.4z',
  graph: 'M2 9h3v5H2zM6.5 5h3v9h-3zM11 2h3v12h-3z',
  pivot: 'M2 2h4v4H2zM7 2h7v4H7zM2 7h4v7H2zM7 7h3v3H7zM11 7h3v3h-3zM7 11h3v3H7zM11 11h3v3h-3z',
  calendar: 'M2 3h12v3H2zM2 7h3.3v3H2zM6.3 7h3.4v3H6.3zM10.7 7H14v3h-3.3zM2 11h3.3v3H2zM6.3 11h3.4v3H6.3z',
  gantt: 'M2 2h7v3H2zM5 6.5h7v3H5zM8 11h6v3H8z',
  activity: 'M8 1.5a6.5 6.5 0 1 0 0 13 6.5 6.5 0 0 0 0-13zm-1 3h1.8v3.4l2.4 1.5-.9 1.5L7 9z',
}
export default {
  name: 'ViewIcon',
  props: { kind: String },

  setup(_props, { expose }) {
    expose({})
    return { SHAPES }
  },
}
</script>

<template>
  <svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path :d="SHAPES[kind]" fill="currentColor" fill-rule="evenodd" /></svg>
</template>
