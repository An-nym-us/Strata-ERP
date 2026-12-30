<script>
// The box in which words of the page are typed where they stand, in the letters they have there. It stays the same box while one goes on
// from words to words, or a phone would put its keyboard away. Its bar is WordTools.vue with LineTools.vue in it, what is pasted into it
// comes through pasting.js, and what its keys do is `typing.does` (typing-on-page.js).
import { computed, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import LineTools from './LineTools.vue'
import WordTools from './WordTools.vue'
import { putCursor, wordsAround } from './cursor-in-words.js'
import { pasteInto } from './pasting.js'
import { plain, readRuns, show } from './runs.js'

// What a phone's keyboard tells of Backspace as well, which tells no key.
const BACK = ['deleteContentBackward', 'deleteWordBackward', 'deleteSoftLineBackward', 'deleteHardLineBackward']

export default {
  name: 'WordsOnPage',
  components: { LineTools, WordTools },
  props: { typing: Object, place: Object },
  emits: ['done', 'said'],

  setup(props, { emit, expose }) {
    expose({})
    const box = ref(null)
    const hasRows = computed(() => ['runs', 'long'].includes(props.typing.kind))
    let done = false
    const finish = () => {
      if (!done) {
        done = true
        emit('done', readRuns(box.value))
      }
    }
    // What is typed is in the draft at once, so that nothing is lost when the page is left in the middle of a word.
    const say = () => done || emit('said', readRuns(box.value))
    // 'kept': the cursor stays where it is, before the same words as it was.
    const fill = () => {
      const { runs, caret } = props.typing
      const next = caret === 'kept' ? Math.max(0, plain(runs).length - wordsAround(box.value).after.length) : caret
      show(runs, box.value)
      putCursor(box.value, next)
    }
    // Words that are chosen, as all are where Tab led to, stay: they stand before the cursor then.
    const enter = (event, isForced) => {
      if (wordsAround(box.value).isChosen) {
        getSelection().collapseToEnd()
      }
      if (props.typing.does.enter({ ...wordsAround(box.value), isForced })) {
        event.preventDefault()
      }
    }
    // While letters of Japanese or Chinese are put together, these keys are the keyboard's own.
    const press = (event) => {
      if (event.isComposing) {
        return
      }
      if (event.key === 'Tab') {
        event.preventDefault()
        props.typing.does.step(event.shiftKey ? -1 : 1)
      } else if (event.key === 'Enter' && (event.ctrlKey || event.metaKey)) {
        enter(event, true)
      }
    }
    const change = (event) => {
      if (event.isComposing) {
        return
      }
      if (event.inputType === 'insertParagraph' || (event.inputType === 'insertLineBreak' && !hasRows.value)) {
        enter(event, false)
      } else if (BACK.includes(event.inputType)) {
        const { before, isChosen } = wordsAround(box.value)
        if (!before && !isChosen) {
          event.preventDefault()
          props.typing.does.back()
        }
      }
    }
    const outside = (event) => event.target.closest('.ws-typing') || finish()
    onMounted(() => {
      fill()
      addEventListener('pointerdown', outside, true)
    })
    watch(
      () => props.typing.runs,
      () => {
        fill()
        box.value.scrollIntoView({ block: 'nearest' })
      },
      { flush: 'post' },
    )
    onBeforeUnmount(() => removeEventListener('pointerdown', outside, true))
    return { box, hasRows, finish, say, press, change, pasteInto }
  },
}
</script>

<template>
  <div class="picked ws-typing" :style="{...place, height: 'auto', minHeight: place.height}" @pointerdown.stop @dblclick.stop>
    <WordTools :box="box" :typing="typing" @changed="say" @done="finish"><LineTools v-if="typing.acts" :acts="typing.acts" @act="typing.does.act($event)" /></WordTools>
    <div ref="box" class="ws-words" contenteditable="true" spellcheck="true" role="textbox" :aria-label="typing.label" :aria-multiline="hasRows" :inputmode="typing.kind === 'number' ? 'numeric' : null" :style="typing.style" @input="say" @keydown.esc.stop.prevent="finish" @keydown="press" @beforeinput="change" @paste.prevent="pasteInto($event, typing.isPlain)" />
  </div>
</template>
