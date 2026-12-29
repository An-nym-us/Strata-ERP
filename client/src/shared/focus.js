// v-focus: the field of a screen to type in first (HTML's own autofocus works only while a page loads). With a value it
// is so only while that is true.
export const focus = { mounted: (element, { value = true }) => value && element.focus() }
