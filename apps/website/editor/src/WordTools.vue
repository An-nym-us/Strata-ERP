<script>
// The bar over words that are being typed on the page (WordsOnPage.vue): their size, their looks, a colour, a link, lists, and done. What
// a press does to the words is in word-box.js. Size, colour and link open a window under the buttons (WordLook.vue, WordLink.vue). What
// stands beside those (LineTools.vue) is given in the slot.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { StudioIcon, t } from 'studio-kit'

import WordLink from './WordLink.vue'
import WordLook from './WordLook.vue'
import { KEYS, keySaid, showChosen, useWordBox } from './word-box.js'
import { COLOURS } from './wording.js'

const LEAST_ABOVE = 50 // pixels: with less room above the words the bar stands below them
const MARKED = ['--spark', '--ink', '--marked', '--on-marked'] // what the page draws marked words with (Stylesheet.cpp); empty where it says nothing

// The buttons: what they do, their icon, what they are called. `opens` a window; `lists` are not in a heading.
const BUTTONS = [
  { does: 'size', icon: 'size', label: t('Size'), opens: true },
  { does: 'b', icon: 'bold', label: t('Bold') },
  { does: 'i', icon: 'italic', label: t('Slanted') },
  { does: 'u', icon: 'underline', label: t('Underlined') },
  { does: 's', icon: 'strike', label: t('Struck out') },
  { does: 'm', icon: 'marker', label: t('Marked') },
  { does: 'colour', icon: 'colour', label: t('Colour'), opens: true },
  { does: 'link', icon: 'link', label: t('Link'), opens: true },
  { does: 'dot', icon: 'dots', label: t('List with dots'), isList: true },
  { does: 'number', icon: 'numbers', label: t('List with numbers'), isList: true },
  { does: 'none', icon: 'plainwords', label: t('Take the looks away') },
].map((one) => ({ ...one, title: KEYS[one.does] ? `${one.label} (${keySaid(KEYS[one.does])})` : one.label, keys: KEYS[one.does] ? keySaid(KEYS[one.does], true) : null }))

export default {
  name: 'WordTools',
  components: { StudioIcon, WordLink, WordLook },
  // `box`: the element the words are typed in; `typing`: what is typed (typing-on-page.js).
  props: { box: { type: Object, default: null }, typing: Object },
  emits: ['changed', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const tools = ref(null)
    const fit = ref({}) // how the tools are kept within the page
    const open = ref('') // the window that is open: 'size', 'colour' or 'link'
    const link = ref(null) // what the window for a link is about
    const isUp = ref(false) // it opens over the bar, where there is room, and hides none of the words
    const isKept = ref(false) // no other colour can be promised to be read there, as where the ground runs into another
    const buttonsNow = () => [...tools.value.querySelectorAll('.ws-tool-row button')].filter((one) => !one.disabled)

    async function openWindow(what) {
      const isFromBar = tools.value.contains(document.activeElement)
      open.value = what
      await nextTick()
      if (what === 'link' || isFromBar) {
        tools.value.querySelector('.ws-word-link select, .ws-word-look [aria-pressed="true"]')?.focus()
      }
    }
    const words = useWordBox(() => props, {
      changed: () => emit('changed'),
      ask: () => {
        link.value = words.linkNow()
        if (link.value) {
          openWindow('link')
        }
      },
      leave: () => buttonsNow()[0].focus(),
    })
    const { chosen, looks, wordsTyped } = words
    const close = () => {
      open.value = ''
      words.back()
    }
    const buttons = computed(() => (props.typing.isPlain ? [] : BUTTONS.filter((one) => !one.isList || !words.isHeading())))
    // Whether the chosen words have it already, for a button that is on or off.
    const isOn = ({ does, isList }) => String(isList ? looks.value.begins === does : Boolean(looks.value[does]))
    const press = ({ does, opens, isList }) => {
      if (opens && open.value === does) {
        close()
        return
      }
      open.value = ''
      if (does === 'link') {
        link.value = words.linkNow()
      }
      if (opens) {
        if (does !== 'link' || link.value) {
          openWindow(does)
        }
      } else if (isList) {
        words.lineUp(does)
      } else if (does === 'none') {
        words.undress()
      } else {
        words.press(does)
      }
    }
    const choose = (value) => {
      const look = open.value
      open.value = ''
      words.wear({ [look]: value || undefined })
      words.back()
    }
    const lead = (to) => {
      open.value = ''
      words.setLink(link.value.around, to)
      words.back()
    }

    // The bar is one stop for Tab, and arrows lead from button to button in it.
    const oneStop = (event) => tools.value.querySelectorAll('.ws-tool-row button').forEach((one) => (one.tabIndex = one === event.target ? 0 : -1))
    const steer = (event) => {
      const by = { ArrowRight: 1, ArrowLeft: -1 }[event.key]
      if (!by) {
        return
      }
      const all = buttonsNow()
      const isTurned = getComputedStyle(tools.value).direction === 'rtl'
      event.preventDefault()
      all.at((all.indexOf(event.target) + (isTurned ? -by : by)) % all.length).focus()
    }

    async function keepWithin() {
      const page = tools.value.closest('.ws-page').getBoundingClientRect()
      fit.value = { maxWidth: `${page.width}px` }
      await nextTick()
      if (!tools.value) {
        return
      }
      const { top, right } = tools.value.getBoundingClientRect()
      const over = right - page.right
      fit.value = { ...fit.value, ...(over > 0 ? { marginLeft: `${-over}px` } : {}) }
      isUp.value = Boolean(open.value) && props.typing.box.top >= LEAST_ABOVE && top - page.top > tools.value.lastElementChild.offsetHeight
    }
    // The page's styles do not reach the box: it is told the colours words have on this ground, those of marked ones with them, and that
    // it stands for a large heading.
    function dressBox() {
      const { element } = props.typing
      if (!props.box || !element) {
        return
      }
      const shown = element.ownerDocument.defaultView.getComputedStyle(element)
      const valueOf = (name) => [name, shown.getPropertyValue(name).trim()]
      const values = COLOURS.map((colour) => valueOf(`--in-${colour}`))
      MARKED.map(valueOf).forEach(([name, value]) => props.box.style.setProperty(name, value))
      tools.value.style.setProperty('--in-rest', shown.color)
      isKept.value = values.some(([, value]) => value.toLowerCase() === 'currentcolor')
      for (const [name, value] of values) {
        props.box.style.setProperty(name, value)
        tools.value.style.setProperty(name, value)
      }
      props.box.classList[/^H[12]$/iu.test(element.nodeName) ? 'add' : 'remove']('heading')
    }
    // The box may stand elsewhere now, and the tools are others than before.
    watch(() => [open.value, props.typing.box, props.typing.acts, props.typing.isPlain], keepWithin, { flush: 'post' })
    watch(() => [props.box, props.typing.element], dressBox, { flush: 'post' })
    // A window is about the letters that were chosen when it opened.
    watch([wordsTyped, () => chosen.value.from, () => chosen.value.to], () => (open.value = ''))
    // For a link these are the letters that will lead somewhere, which may be more than were chosen.
    watch([open, link], ([what]) => showChosen(props.box, what === 'link' ? link.value.around : what ? [chosen.value.from, chosen.value.to] : null), { flush: 'post' })
    onBeforeUnmount(() => showChosen(null))
    onMounted(keepWithin)
    return { tools, fit, open, link, isUp, isKept, looks, buttons, isOn, press, choose, lead, close, oneStop, steer, LEAST_ABOVE, t }
  },
}
</script>

<template>
  <div ref="tools" class="ws-tools" :class="{below: typing.box.top < LEAST_ABOVE, upwards: isUp}" :style="fit" @mousedown="$event.target.closest('select, input') || $event.preventDefault()" @keydown.esc.stop.prevent="close">
    <div class="ws-tool-row" role="toolbar" :aria-label="t('How the words look')" @focusin="oneStop" @keydown="steer">
      <button v-for="one in buttons" :key="one.does" type="button" :title="one.title" :aria-label="one.label" :aria-keyshortcuts="one.keys" :aria-pressed="one.opens ? null : isOn(one)" :aria-expanded="one.opens ? String(open === one.does) : null" @click="press(one)"><StudioIcon :name="one.icon" /></button>
      <slot /><button type="button" :title="t('Done')" @click="$emit('done')"><StudioIcon name="tick" /></button>
    </div>
    <WordLink v-if="open === 'link'" :key="link.around.join()" :to="link.to" :is-new="link.isNew" @done="lead" />
    <WordLook v-else-if="open" :look="open" :model-value="looks[open]" :hint="open === 'colour' && isKept ? t('Other colours could not be read here, so words keep the colour of the rest.') : ''" @update:model-value="choose" />
  </div>
</template>
