<script>
// The menu "Actions" of the records on a list or a form, in the panel while nothing is picked: which entries somebody put into it, and the
// window they are changed in (OwnActionsWork.vue). Nothing is drawn where there can be none.
import { onMounted, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { giveSide, useSide } from '../kit/own-side.js'
import OwnActionsWork from './OwnActionsWork.vue'
import { actionsOf } from './own-actions.js'

export default {
  name: 'OwnActions',
  components: { OwnActionsWork, PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const board = actionsOf(screen)
    giveSide(() => board) // the windows to publish in and of the history are about the actions here, not about the screen
    onMounted(board.learn)
    const isOpen = ref(false)
    const start = (name = '') => {
      board.picked = name
      isOpen.value = true
    }
    return { screen, board, isOpen, start, t }
  },
}
</script>

<template>
  <PanelPart v-if="board.isThere" :title="t('The menu Actions')">
    <p v-if="!board.draft.content.length" class="st-hint">{{ t('What people can do at once with the records they chose. Nothing was put into it here yet.') }}</p>
    <button v-for="one in board.draft.content" :key="one.name" type="button" class="st-choice" @click="start(one.name)"><StudioIcon name="tick" />{{ one.label }}</button>
    <button type="button" class="st-button" @click="start()"><StudioIcon name="pen" />{{ t('Change these...') }}</button>
    <OwnActionsWork v-if="isOpen" :screen="screen" @close="isOpen = false" />
  </PanelPart>
</template>
