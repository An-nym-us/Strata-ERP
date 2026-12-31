<script>
// A many2one field: the record's name, a box that finds another record by typing, and an
// arrow that opens the record, where the server said the user may open such records.
import { computed, inject } from 'vue'

import { nameOf, rememberName } from '../shared/store.js'
import { useMatches } from '../shared/matches.js'
import MatchList from '../shared/MatchList.vue'
import { t } from '../shared/texts.js'

export default {
  name: 'Many2oneField',
  components: { MatchList },
  // link: what the view says of it, whether it opens and how many letters are typed before it is searched (linkOptions, views.js)
  props: { field: Object, modelValue: [Object, Number], readonly: Boolean, required: Boolean, placeholder: String, within: Function, link: { type: Object, default: () => ({ opens: true, letters: 0 }) } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const matches = useMatches(() => props.field.model, () => [], () => (props.within ? props.within() : []), () => props.link.letters)
    const name = computed(() => {
      const value = props.modelValue
      if (!value) {
        return ''
      }
      return typeof value === 'object' ? value.name || nameOf(props.field.model, value.id) : nameOf(props.field.model, value)
    })
    const pick = (pair) => {
      rememberName(props.field.model, pair[0], pair[1])
      emit('update:modelValue', { id: pair[0], name: pair[1] })
      matches.state.open = false
      matches.state.typed = ''
    }
    const clear = () => {
      matches.state.typed = '' // the box may still be typed in: it keeps the finger's or the mouse's focus
      emit('update:modelValue', null)
    }
    // Only in a form's own fields (a line of a list has no trail to go deeper along).
    const form = inject('form', null)
    const idOf = (value) => (value && typeof value === 'object' ? value.id : value)
    const opens = computed(() => Boolean(props.field.open && props.link.opens && props.modelValue && form && form.openLink))
    const open = () => form.openLink(props.field.model, idOf(props.modelValue))
    const typing = (event) => {
      matches.state.typed = event.target.value
      matches.state.open = true
      matches.ask()
    }
    const focus = () => {
      matches.state.typed = ''
      matches.show()
    }
    return { name, opens, open, matches: matches.state, hide: matches.hide, move: matches.move, pick, clear, typing, focus, enter: (event) => matches.enter(event, pick), escape: matches.escape, t }
  },
}
</script>

<template>
  <span v-if="readonly" class="f-read">{{ name }}<button v-if="opens" class="inline rel-open" type="button" :title="t('Open')" :aria-label="t('Open')" @click="open">→</button></span>
  <div v-else class="rel" :class="{opens}">
    <input
      type="text" class="f-input" :value="matches.open ? matches.typed : name" :placeholder="matches.open && name ? name : placeholder"
      @focus="focus" @input="typing" @blur="hide" @keydown.down.prevent="move(1)" @keydown.up.prevent="move(-1)" @keydown.enter="enter" @keydown.esc="escape"
    >
    <button v-if="opens" class="rel-open" :class="{alone: required}" type="button" :title="t('Open')" :aria-label="t('Open')" @click="open">→</button>
    <button v-if="modelValue && !required" class="rel-clear" type="button" :aria-label="t('Clear')" @mousedown.prevent @click="clear">×</button>
    <MatchList v-if="matches.open && (matches.found.length || matches.wants)" :matches="matches" @pick="pick" />
  </div>
</template>
