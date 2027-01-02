<script>
// A many2many field as tags: each record is a tag with a cross, and typing finds more to add.
import { nameOf, rememberName, tintOf } from '../shared/store.js'
import { useMatches } from '../shared/matches.js'
import MatchList from '../shared/MatchList.vue'
import { t } from '../shared/texts.js'

export default {
  name: 'Many2manyTags',
  components: { MatchList },
  // placeholder: what the empty field says of itself ("Every company"); with tags in it, how to add more; letters: how many are typed before it is searched
  props: { field: Object, modelValue: Array, readonly: Boolean, placeholder: String, within: Function, letters: { type: Number, default: 0 } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const matches = useMatches(() => props.field.model, () => props.modelValue || [], () => (props.within ? props.within() : []), () => props.letters)
    const add = (pair) => {
      rememberName(props.field.model, pair[0], pair[1])
      emit('update:modelValue', [...(props.modelValue || []), pair[0]])
      matches.state.typed = ''
      matches.ask()
    }
    const remove = (id) => emit('update:modelValue', (props.modelValue || []).filter((other) => other !== id))
    const typing = (event) => {
      matches.state.typed = event.target.value
      matches.state.open = true
      matches.ask()
    }
    const label = (id) => nameOf(props.field.model, id)
    return { matches: matches.state, show: matches.show, hide: matches.hide, move: matches.move, add, remove, typing, enter: (event) => matches.enter(event, add), escape: matches.escape, label, tintOf, t }
  },
}
</script>

<template>
  <div class="tags">
    <span v-for="id in modelValue || []" :key="id" class="tag" :class="`tint-${tintOf(field, id) % 12}`">{{ label(id) }}<button v-if="!readonly" class="tag-x" type="button" :aria-label="t('Remove')" @click="remove(id)">×</button></span>
    <div v-if="!readonly" class="rel tags-add">
      <input
        type="text" class="f-input" :value="matches.typed" :placeholder="placeholder && !(modelValue || []).length ? placeholder : t('Search to add...')"
        @focus="show" @input="typing" @blur="hide" @keydown.down.prevent="move(1)" @keydown.up.prevent="move(-1)" @keydown.enter="enter" @keydown.esc="escape"
      >
      <MatchList v-if="matches.open && (matches.found.length || matches.wants)" :matches="matches" @pick="add" />
    </div>
  </div>
</template>
