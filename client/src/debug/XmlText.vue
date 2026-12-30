<script>
// XML being written: a real textarea over the coloured pieces of the same text, with line numbers, the lines that something is
// wrong with marked, and what may come next offered while typing. It asks the server nothing and keeps nothing: it says what
// the person typed, and that they want to save.
import { computed, nextTick, ref, watch } from 'vue'

import { t } from '../shared/texts.js'
import { indentAfter, lineOf, piecesOf, placeOf } from './xml-text.js'
import { placeIn, withWord } from './xml-words.js'

const HIGH = 20 // pixels of a line, as editor.css draws it
const KINDS = { tag: 'xml-tag', name: 'xml-name', value: 'xml-value', comment: 'xml-comment', other: 'xml-other', text: '' } // the look of each piece
const TAB = 4 // letters a tab is as wide as
const MOST_COLOURED = 40_000 // letters: a longer text is drawn plain, so that typing in it is not held up

export default {
  name: 'XmlText',

  props: {
    text: { type: String, default: '' },
    faults: { type: Array, default: () => [] }, // [{ line, column, why }]
    busy: Boolean,
    offer: { type: Function, default: () => ({ from: 0, words: [] }) }, // (place) => what may stand there (xml-words.js, wordsAt)
  },

  emits: ['write', 'save'],

  setup(props, { emit, expose }) {
    const input = ref(null)
    const scrolled = ref({ top: 0, left: 0 })
    const caret = ref(0)
    const chosen = ref(0)
    const asked = ref(false) // whether words are offered now
    const leaving = ref(false) // Escape was pressed: the next Tab leaves the text, so a keyboard is never kept in it
    const pieces = computed(() => (props.text.length > MOST_COLOURED ? [{ kind: 'text', text: props.text }] : piecesOf(props.text)))
    const lines = computed(() => {
      const wrong = new Map(props.faults.map((fault) => [fault.line, fault.why]))
      return Array.from({ length: lineOf(props.text, props.text.length).line }, (_, at) => ({ number: at + 1, why: wrong.get(at + 1) || '' }))
    })
    const place = computed(() => (asked.value ? placeIn(props.text, caret.value) : null))
    const offered = computed(() => (place.value ? props.offer(place.value) : { from: 0, words: [] }))
    // Where the words stand: under the line one writes in, at the word's first letter.
    const under = computed(() => {
      const { line } = lineOf(props.text, offered.value.from)
      const letters = props.text.slice(placeOf(props.text, line, 1), offered.value.from)
      const wide = [...letters].reduce((sum, letter) => sum + (letter === '\t' ? TAB - (sum % TAB) : 1), 0)
      return { top: `${(line * HIGH) + 10 - scrolled.value.top}px`, left: `calc(${wide}ch + 10px - ${scrolled.value.left}px)` }
    })
    const isOffering = computed(() => offered.value.words.length > 0)
    watch(offered, () => (chosen.value = 0))

    const follow = () => (caret.value = input.value ? input.value.selectionStart : 0)
    const typed = (event) => {
      emit('write', event.target.value)
      follow()
      asked.value = true
    }
    // As typed by hand, so that the browser's own Undo takes it back.
    const put = (from, to, words, at = from + words.length) => {
      const box = input.value
      box.focus()
      box.setSelectionRange(from, to)
      if (!document.execCommand || !document.execCommand('insertText', false, words)) {
        box.setRangeText(words, from, to, 'end')
        emit('write', box.value)
      }
      box.setSelectionRange(at, at)
      follow()
    }
    const take = (one) => {
      const got = withWord(props.text, caret.value, place.value, offered.value.from, one.word)
      put(got.from, caret.value, got.put, got.caret)
      asked.value = got.more
    }
    const move = (step) => {
      chosen.value = (chosen.value + step + offered.value.words.length) % offered.value.words.length
      nextTick().then(() => input.value && input.value.parentElement.querySelector('.xml-word.on')?.scrollIntoView({ block: 'nearest' }))
    }
    const HOLDS = { ArrowDown: () => move(1), ArrowUp: () => move(-1), Enter: () => take(offered.value.words[chosen.value]), Tab: () => take(offered.value.words[chosen.value]), Escape: () => (asked.value = false) }
    const WRITES = { Tab: () => put(input.value.selectionStart, input.value.selectionEnd, '    '), Enter: () => put(input.value.selectionStart, input.value.selectionEnd, `\n${indentAfter(props.text, input.value.selectionStart)}`) }
    // What a key does; nothing for those the textarea answers itself.
    const meaning = (event) => {
      const command = (event.ctrlKey || event.metaKey) && !event.altKey
      if (command && event.key.toLowerCase() === 's') {
        return () => emit('save')
      }
      if (event.ctrlKey && event.key === ' ') {
        return () => {
          follow()
          asked.value = true
        }
      }
      if (command || event.altKey || event.shiftKey || props.busy) {
        return null
      }
      if (isOffering.value && HOLDS[event.key]) {
        return HOLDS[event.key]
      }
      return leaving.value && event.key === 'Tab' ? null : WRITES[event.key]
    }
    const pressed = (event) => {
      const run = meaning(event)
      const left = event.key === 'Escape' && !isOffering.value
      if (run) {
        event.preventDefault()
        event.stopPropagation()
        run()
      }
      leaving.value = left
    }
    // To a place of the text, and its line into sight.
    const goToPlace = async (at) => {
      await nextTick()
      const box = input.value
      if (!box) {
        return
      }
      box.focus()
      box.setSelectionRange(at, at)
      box.scrollTop = Math.max(0, (lineOf(box.value, at).line * HIGH) - (box.clientHeight / 2))
      follow()
    }
    const goTo = (line, column = 1) => goToPlace(placeOf(props.text, line, column || 1))
    expose({ goTo, goToPlace })
    const scroll = (event) => (scrolled.value = { top: event.target.scrollTop, left: event.target.scrollLeft })
    const leave = () => (asked.value = false)
    return { t, KINDS, input, scrolled, pieces, lines, chosen, offered, isOffering, under, typed, pressed, take, scroll, leave, follow, goTo, goToPlace }
  },
}
</script>

<template>
  <div class="xml-text" :aria-busy="busy ? 'true' : 'false'">
    <div class="xml-numbers" aria-hidden="true"><div :style="{transform: `translateY(${-scrolled.top}px)`}"><div v-for="line in lines" :key="line.number" class="xml-number" :class="{wrong: line.why}" :title="line.why || null">{{ line.number }}</div></div></div>
    <div class="xml-pane">
      <pre class="xml-colours" aria-hidden="true" :style="{transform: `translate(${-scrolled.left}px, ${-scrolled.top}px)`}"><span v-for="line in lines.filter((one) => one.why)" :key="line.number" class="xml-wrong" :style="{top: `${(line.number - 1) * 20 + 10}px`}" /><span v-for="(piece, at) in pieces" :key="at" :class="KINDS[piece.kind]">{{ piece.text }}</span></pre>
      <textarea
        ref="input"
        class="xml-input"
        :value="text"
        :readonly="busy"
        :aria-label="t('Changes to this screen, as XML')"
        :aria-invalid="faults.length ? 'true' : null"
        :aria-expanded="isOffering"
        aria-autocomplete="list"
        aria-describedby="xml-help"
        spellcheck="false"
        autocomplete="off"
        autocapitalize="off"
        wrap="off"
        @input="typed"
        @keydown="pressed"
        @click="leave"
        @blur="leave"
        @scroll="scroll"
      />
      <div v-if="isOffering" class="xml-words" role="listbox" :aria-label="t('What may stand here')" :style="under">
        <div v-for="(one, at) in offered.words" :key="one.word" class="xml-word" :class="{on: at === chosen}" role="option" :aria-selected="at === chosen" @pointerdown.prevent="take(one)"><span>{{ one.word }}</span><small v-if="one.hint">{{ one.hint }}</small></div>
      </div>
    </div>
  </div>
</template>
