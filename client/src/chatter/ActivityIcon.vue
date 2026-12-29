<script>
// The small picture of a kind of activity (mail.activity.type's `icon`).
const SHAPES = {
  call: 'M3.2 1.6l2.5-.5 1.2 3-1.5 1.2a8.4 8.4 0 0 0 4 4l1.3-1.5 3 1.2-.5 2.6c-.1.6-.6 1-1.2 1A11 11 0 0 1 2.2 2.8c0-.6.4-1.1 1-1.2z',
  meeting: 'M5.5 7a2.5 2.5 0 1 0 0-5 2.5 2.5 0 0 0 0 5zm5.5.5a2 2 0 1 0 0-4 2 2 0 0 0 0 4zM1 13.5c0-2.8 2-4.8 4.5-4.8s4.5 2 4.5 4.8zm10.3 0H15c0-2.4-1.6-4.2-3.9-4.2-.5 0-1 .1-1.4.3 1 1 1.6 2.3 1.6 3.9z',
  todo: 'M6.3 12.5L2 8.2l1.6-1.6 2.7 2.7 6.1-6.1L14 4.8z',
  document: 'M3.5 1.5h6l3 3v10h-9zm5.2 1v2.8h2.8zM5 8h6v1.2H5zm0 2.6h6v1.2H5z',
  star: 'M8 1.3l2 4.3 4.7.6-3.5 3.2.9 4.7L8 11.8l-4.1 2.3.9-4.7L1.3 6.2 6 5.6z',
  clock: 'M8 1.5a6.5 6.5 0 1 0 0 13 6.5 6.5 0 0 0 0-13zm-.8 3h1.5v3.4l2.4 1.5-.8 1.3-3.1-1.9z',
  bell: 'M8 1.2c.6 0 1 .4 1 1v.4c2 .5 3.4 2.2 3.4 4.4v3l1.2 1.6v.9H2.4v-.9L3.6 10V7c0-2.2 1.4-3.9 3.4-4.4v-.4c0-.6.4-1 1-1zM6.4 13.2h3.2a1.6 1.6 0 0 1-3.2 0z',
  eye: 'M8 3.2c3.3 0 5.9 2 7 4.8-1.1 2.8-3.7 4.8-7 4.8S2.1 10.8 1 8c1.1-2.8 3.7-4.8 7-4.8zm0 1.9a2.9 2.9 0 1 0 0 5.8 2.9 2.9 0 0 0 0-5.8zm0 1.5a1.4 1.4 0 1 1 0 2.8 1.4 1.4 0 0 1 0-2.8z',
}
export default {
  name: 'ActivityIcon',
  props: { icon: String },

  setup(_props, { expose }) {
    expose({})
    return { SHAPES }
  },
}
</script>

<template>
  <svg class="act-icon" viewBox="0 0 16 16" width="15" height="15" aria-hidden="true"><path :d="SHAPES[icon] || SHAPES.todo" fill="currentColor" fill-rule="evenodd" /></svg>
</template>
