<script>
// Asks what a new document is called, whether it is a letter or a sheet of labels, and makes it: one that begins with its title, or a copy
// of another one. Nobody else sees it before it is published.
import { ref, toValue } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { useSide } from '../kit/own-side.js'
import { same } from '../kit/written.js'
import NewSheet from './NewSheet.vue'

const LONGEST = 80 // letters of a name, as the server has it

export default {
  name: 'NewDocument',
  directives: { focus },
  components: { DialogBox, NewSheet },
  props: { of: { type: String, default: '' } }, // what the document is called that is copied, '' for a new one
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const side = useSide()
    const original = toValue(() => props.of) // the window stands for one document as long as it is open
    const isCopy = Boolean(original)
    const name = ref(isCopy ? t('{0} (copy)', original).slice(0, LONGEST) : '')
    const sheet = ref(null) // of a sheet of labels how it is divided, null for a letter
    const busy = ref(false)
    const go = oneAtATime(async () => {
      if (name.value.trim()) {
        await attempt(async () => {
          await (isCopy ? side.documents.copy(name.value.trim()) : side.documents.make(name.value.trim(), sheet.value))
          emit('close')
        })
      }
    }, busy)
    const hasDraft = isCopy && !same(side.draft.content, side.draft.published.content)
    const words = isCopy
      ? { title: t('Copy this document'), label: t('What the copy is called in the Print menu'), go: t('Copy it') }
      : { title: t('A new document to print'), label: t('What it is called in the Print menu'), go: t('Make it') }
    const pick = (event) => isCopy && event.target.select() // so that the first letter typed is the first of another name
    return { isCopy, name, sheet, busy, go, hasDraft, words, pick, LONGEST, t }
  },
}
</script>

<template>
  <DialogBox :title="words.title" :busy="busy" @close="$emit('close')">
    <NewSheet v-if="!isCopy" v-model="sheet" />
    <label class="st-row"><span class="st-label">{{ words.label }}</span><input v-model="name" v-focus type="text" :maxlength="LONGEST" :placeholder="sheet ? t('Labels') : t('Delivery note')" @focus="pick" @keydown.enter="go"></label>
    <template v-if="isCopy">
      <p class="st-hint">{{ t('The copy stands by itself. When an app changes the original later, the copy stays as it is now. Who gets which part on paper stays the same in the copy.') }}</p>
      <p v-if="hasDraft" class="st-warning">{{ t('Your changes that are not published yet are not in the copy.') }}</p>
    </template>
    <p v-else class="st-hint">{{ t('It begins with its title alone. You put the rest on it, and people can print it once you publish it.') }}</p>
    <template #foot>
      <button type="button" class="btn" :disabled="busy" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="busy || !name.trim()" @click="go">{{ words.go }}</button>
    </template>
  </DialogBox>
</template>
