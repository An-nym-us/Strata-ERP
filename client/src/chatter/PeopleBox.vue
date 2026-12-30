<script>
// The list of people under a box someone types a name in: those who may open the record, and
// nobody else. The box itself is in the slot and gets `keys` for its keydown; `typed` is what is
// looked for, null while there is nothing to look for. Tab picks too, but while the people are only `offered`,
// nothing being typed: then it goes on to the next box, as everywhere.
import { ref, watch } from 'vue'

import { peopleFor } from './chatter.js'
import FaceMark from '../shared/FaceMark.vue'

export default {
  name: 'PeopleBox',
  components: { FaceMark },
  props: { model: String, id: Number, typed: { type: String, default: null }, offered: Boolean },
  emits: ['pick'],

  setup(props, { emit, expose }) {
    expose({})
    const found = ref([])
    const at = ref(0)
    let timer = null
    let asked = 0
    const look = () => {
      clearTimeout(timer)
      asked += 1
      const mine = asked
      if (props.typed === null) {
        found.value = []
        return
      }
      timer = setTimeout(async () => {
        const people = await peopleFor(props.model, props.id, props.typed).catch(() => [])
        if (mine === asked) {
          found.value = people
          at.value = 0
        }
      }, 120)
    }
    watch(() => props.typed, look, { immediate: true })
    const pick = (one) => {
      emit('pick', one)
      found.value = []
    }
    // The arrows, Enter and Tab are the list's while there is one; every other key is the box's.
    const keys = (event) => {
      if (!found.value.length) {
        return false
      }
      const step = { ArrowDown: 1, ArrowUp: -1 }[event.key]
      if (step) {
        at.value = (at.value + step + found.value.length) % found.value.length
      } else if (event.key === 'Enter' || (event.key === 'Tab' && !props.offered)) {
        pick(found.value[at.value])
      } else if (event.key === 'Escape') {
        found.value = []
      } else {
        return false
      }
      event.preventDefault()
      event.stopPropagation()
      return true
    }
    return { found, at, pick, keys }
  },
}
</script>

<template>
  <div class="people-box">
    <slot :keys="keys" />
    <div v-if="found.length" class="people-list" role="listbox">
      <button v-for="(one, index) in found" :key="one.id" class="people-item" :class="{on: index === at}" type="button" role="option" :aria-selected="index === at" @mousedown.prevent="pick(one)"><FaceMark :id="one.id" :name="one.name" model="res.users" />{{ one.name }}</button>
    </div>
  </div>
</template>
