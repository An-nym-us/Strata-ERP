<script>
// Typing in a page's words where they stand, in the letters they have there, with bold, italic, marked words and links.
import { nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { StudioIcon, notify, t } from 'studio-kit'

import LinkPicker from './LinkPicker.vue'
import { LINK, readRuns, show } from './runs.js'

export default {
  name: 'WordsOnPage',
  components: { LinkPicker, StudioIcon },
  props: { typing: Object, place: Object },
  emits: ['done', 'said'],

  setup(props, { emit, expose }) {
    expose({})
    const box = ref(null)
    const tools = ref(null)
    const fit = ref({}) // how the tools are kept within the page
    const link = ref(null) // where the marked words shall lead, null while nobody asks
    let chosen = null // what was marked when the link was asked for
    let done = false
    const finish = () => {
      if (!done) {
        done = true
        emit('done', readRuns(box.value))
      }
    }
    // What is typed is in the draft at once, so that nothing is lost when the page is left in the middle of a word.
    const say = () => done || emit('said', readRuns(box.value))
    const make = (what) => document.execCommand(what)
    // Takes the mark off every marked piece the choice reaches; the browser's own command leaves a <mark> as it is.
    const takeMarks = (selection, { startContainer, startOffset, endContainer, endOffset }) => {
      const marked = [...box.value.querySelectorAll('mark, [style*="background-color"]')].filter((one) => selection.containsNode(one, true))
      marked.forEach((one) => (one.matches('mark') ? one.replaceWith(...one.childNodes) : (one.style.backgroundColor = '')))
      if (startContainer.isConnected && endContainer.isConnected) {
        selection.setBaseAndExtent(startContainer, startOffset, endContainer, endOffset)
      }
      say()
    }
    // Marks the words that are chosen, or takes the mark away where they begin with one.
    const mark = () => {
      const selection = getSelection()
      if (!selection.rangeCount || selection.isCollapsed) {
        notify(t('Choose the words to mark first.'))
        return
      }
      const range = selection.getRangeAt(0)
      const chosenWords = document.createElement('div')
      chosenWords.append(range.cloneContents())
      const [first] = readRuns(chosenWords)
      const inner = range.commonAncestorContainer
      const around = (inner.nodeType === Node.ELEMENT_NODE ? inner : inner.parentElement).closest('.ws-words mark, .ws-words [style*="background-color"]')
      const isMarked = (first && first.m) || (around && !['transparent', 'rgba(0, 0, 0, 0)'].includes(around.style.backgroundColor))
      if (isMarked) {
        takeMarks(selection, range)
      } else {
        document.execCommand('hiliteColor', false, '#ffd23f')
      }
    }
    const askLink = () => {
      const selection = getSelection()
      chosen = selection.rangeCount ? selection.getRangeAt(0).cloneRange() : null
      const around = chosen && chosen.startContainer.parentElement.closest('.ws-words a')
      if (chosen && chosen.collapsed) {
        if (!around) {
          notify(t('Mark the words that shall lead somewhere first.'))
          return
        }
        chosen.selectNodeContents(around)
      }
      link.value = around ? around.getAttribute('href') : ''
    }
    const setLink = () => {
      const selection = getSelection()
      box.value.focus()
      selection.removeAllRanges()
      if (chosen) {
        selection.addRange(chosen)
      }
      document.execCommand(LINK.test(link.value) ? 'createLink' : 'unlink', false, link.value)
      link.value = null
    }
    // Pasted words come without the looks they had elsewhere.
    const paste = (event) => document.execCommand('insertText', false, event.clipboardData.getData('text/plain'))
    const outside = (event) => event.target.closest('.ws-typing') || finish()
    async function keepWithin() {
      const page = tools.value.closest('.ws-page').getBoundingClientRect()
      fit.value = { maxWidth: `${page.width}px` }
      await nextTick()
      const over = tools.value ? tools.value.getBoundingClientRect().right - page.right : 0
      fit.value = { ...fit.value, ...(over > 0 ? { marginLeft: `${-over}px` } : {}) }
    }
    watch(link, keepWithin, { flush: 'post' })
    onMounted(() => {
      keepWithin()
      show(props.typing.runs, box.value)
      box.value.focus()
      getSelection().selectAllChildren(box.value)
      addEventListener('pointerdown', outside, true)
    })
    onBeforeUnmount(() => removeEventListener('pointerdown', outside, true))
    return { box, tools, fit, link, finish, say, make, mark, askLink, setLink, paste, t }
  },
}
</script>

<template>
  <div class="ws-typing" :style="{...place, height: 'auto', minHeight: place.height}" @pointerdown.stop @dblclick.stop>
    <div ref="tools" class="ws-tools" :class="{below: typing.box.top < 50}" :style="fit" @mousedown="$event.target.closest('select, input') || $event.preventDefault()">
      <template v-if="link === null"><template v-if="!typing.isPlain"><button type="button" :title="t('Bold')" @click="make('bold')"><StudioIcon name="bold" /></button><button type="button" :title="t('Italic')" @click="make('italic')"><StudioIcon name="italic" /></button><button type="button" :title="t('Marked')" @click="mark"><StudioIcon name="marker" /></button><button type="button" :title="t('Link')" @click="askLink"><StudioIcon name="link" /></button></template><button type="button" :title="t('Done')" @click="finish"><StudioIcon name="tick" /></button></template>
      <form v-else @submit.prevent="setLink"><LinkPicker v-model="link" :none="t('No link')" /><button type="submit" :title="t('Done')"><StudioIcon name="tick" /></button></form>
    </div>
    <div ref="box" class="ws-words" contenteditable="true" spellcheck="true" :style="typing.style" @input="say" @keydown.esc.stop.prevent="finish" @keydown.enter="($event.ctrlKey || typing.isPlain) && ($event.preventDefault(), finish())" @paste.prevent="paste" />
  </div>
</template>
