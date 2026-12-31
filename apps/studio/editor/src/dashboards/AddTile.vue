<script>
// What can be put on a dashboard: each kind of tile, to drag to a place or to click. One that counts or lists something asks what
// first, by the menus people know.
import { computed, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { takeUp } from '../kit/dragging.js'
import { finds } from '../kit/finding.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { KINDS } from './choices.js'
import { isNumber } from './sums.js'

export default {
  name: 'AddTile',
  directives: { focus },
  components: { DialogBox, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const find = ref('')
    const listed = computed(() => board.countable.filter((one) => finds(find.value, one.name)))
    const drag = (event, { type, span, rows, label }) => board.dragTile && takeUp(event, board.dragTile({ type, col: 1, row: 1, span, rows }, label))
    const add = (type) => {
      find.value = ''
      board.add(type)
    }
    const addAbout = (about) => attempt(() => board.addAbout(about))
    // Enter takes the one screen that is left of those looked for; of several nobody knows which is meant.
    const enter = () => {
      if (find.value.trim() && listed.value.length === 1) {
        addAbout(listed.value[0])
      }
    }
    // A sum needs a number to be worked out of.
    const kinds = computed(() => KINDS.map((kind) => (kind.type === 'sum' && !board.items.some(isNumber) ? { ...kind, hint: t('Put a number on the dashboard first.'), isMissing: true } : kind)))
    const isList = computed(() => board.asking?.type === 'records')
    return { board, find, listed, drag, add, addAbout, enter, isList, kinds, t }
  },
}
</script>

<template>
  <p class="st-hint">{{ t('Drag one to its place, or click to put it where there is room.') }}</p>
  <div class="st-works"><button v-for="kind in kinds" :key="kind.type" type="button" :disabled="kind.isMissing" @pointerdown="drag($event, kind)" @click="add(kind.type)"><StudioIcon :name="kind.icon" :size="24" /><b>{{ kind.label }}</b><small>{{ kind.hint }}</small></button></div>
  <DialogBox v-if="board.asking" :title="isList ? t('What should it list?') : t('What do you want to count?')" @close="board.asking = null">
    <div class="st-picker">
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')" @keydown.enter.prevent="enter"></label>
      <p v-if="!listed.length" class="st-hint">{{ find ? t('No screen is called that.') : t('There is no screen to choose from.') }}</p>
      <div class="st-offers"><button v-for="one in listed" :key="`${one.action} ${one.name}`" type="button" class="st-choice" @click="addAbout(one)"><StudioIcon name="form" />{{ one.name }}</button></div>
    </div>
  </DialogBox>
</template>
