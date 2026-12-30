<script>
// Asks before a thing is hidden, taken off, kept to a role or called otherwise although somebody needs it. The change shows on
// the screen behind it already; "Keep it", Escape and a press beside it take it back.
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { t } from '@client/shared/texts.js'
import NeedLines from '../kit/NeedLines.vue'
import StudioIcon from '../kit/StudioIcon.vue'

export default {
  name: 'NeedsDialog',
  directives: { focus },
  components: { DialogBox, NeedLines, StudioIcon },
  // question: { title, picture, lines, stops, role, keep, go, reply('keep' | 'go' | 'role') }
  props: { question: Object },

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <DialogBox :title="question.title" question middle @close="question.reply('keep')">
    <div class="st-asked"><span class="st-asked-picture"><StudioIcon :name="question.picture" :size="30" /></span>
      <p>{{ question.stops ? t('It has to stay, so this could not be published:') : t('It is still needed:') }}</p></div>
    <NeedLines :lines="question.lines" />
    <template #foot>
      <button v-if="!question.stops" type="button" class="btn" @click="question.reply('go')">{{ question.go }}</button>
      <button v-else-if="question.role" type="button" class="btn" @click="question.reply('role')">{{ t('Show it only to a role') }}</button>
      <button v-focus type="button" class="btn primary" @click="question.reply('keep')">{{ question.keep }}</button>
    </template>
  </DialogBox>
</template>
