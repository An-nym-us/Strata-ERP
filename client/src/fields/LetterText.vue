<script>
// A text for emails being written (`widget="letter_text"`): words, and fields of the record it will be used on, chosen from
// a list and standing in the text as marks that are written over or taken out as one. letter-text.js does the rest.
import { onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { choicesOf, labelOf, piecesOf, writtenIn } from './letter-text.js'
import { t } from '../shared/texts.js'
import FieldMenu from '../charts/FieldMenu.vue'

const PAUSE = 700 // milliseconds without a key before the example under it is made anew

export default {
  name: 'LetterText',
  components: { FieldMenu },
  props: { modelValue: String, model: String, single: Boolean, readonly: Boolean, placeholder: String, label: String },
  emits: ['update:modelValue', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const box = ref(null)
    const choices = ref([])
    let waiting = 0
    const markFor = (path) => {
      const mark = document.createElement('span')
      mark.className = 'letter-mark'
      mark.contentEditable = 'false'
      mark.dataset.path = path
      mark.textContent = path
      labelOf(props.model, path).then((label) => (mark.textContent = label))
      return mark
    }
    const draw = () => box.value.replaceChildren(...piecesOf(props.modelValue).flatMap((piece) => (piece.path === undefined ? [piece.text] : [markFor(piece.path), '​'])))
    const offer = async () => (choices.value = props.readonly || !props.model ? [] : await choicesOf(props.model).catch(() => [])) // none where the person may not see such records
    onBeforeUnmount(() => clearTimeout(waiting))
    onMounted(() => {
      draw()
      offer()
    })
    watch(() => props.modelValue, (text) => (text || '') !== writtenIn(box.value) && draw())
    watch(() => props.model, () => {
      draw()
      offer()
    })
    const typing = () => {
      emit('update:modelValue', writtenIn(box.value))
      clearTimeout(waiting)
      waiting = setTimeout(() => emit('done'), PAUSE)
    }
    // Where the next field goes: where one last was in the text, else at its end.
    let caret = null
    const leave = () => {
      if (!box.value) {
        return // the screen is gone: the form kept every key already
      }
      const chosen = window.getSelection()
      caret = chosen.rangeCount && box.value.contains(chosen.anchorNode) ? chosen.getRangeAt(0).cloneRange() : caret
      clearTimeout(waiting)
      emit('done')
    }
    const add = (chosen) => {
      const range = caret && box.value.contains(caret.startContainer) ? caret : document.createRange()
      if (range !== caret) {
        range.selectNodeContents(box.value)
        range.collapse(false)
      }
      range.deleteContents()
      const after = document.createTextNode('​') // for the caret to stand in behind a mark at the end
      range.insertNode(after)
      range.insertNode(markFor(chosen.replace(':', '.').replace(/\.$/u, '')))
      box.value.focus()
      window.getSelection().collapse(after, 1)
      typing()
    }
    const press = (event) => props.single && event.key === 'Enter' && event.preventDefault()
    const paste = (event) => {
      event.preventDefault()
      const text = event.clipboardData.getData('text/plain')
      document.execCommand('insertText', false, props.single ? text.replace(/\s+/gu, ' ') : text)
    }
    return { box, choices, typing, leave, add, press, paste, t }
  },
}
</script>

<template>
  <div class="letter-text" :class="{single}">
    <div ref="box" class="letter-box" :class="readonly ? 'f-read' : 'f-input'" :contenteditable="!readonly" role="textbox" :aria-multiline="!single" :aria-label="label" :data-empty="modelValue ? null : placeholder || null" @input="typing" @blur="leave" @keydown="press" @paste="paste" />
    <FieldMenu v-if="!readonly && choices.length" class="letter-add" :options="choices" @pick="add">+ {{ t('Field') }}</FieldMenu>
  </div>
</template>
