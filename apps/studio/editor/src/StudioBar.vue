<script>
// The bar of Studio: the way out, the sides, what is worked on, undo and redo, how it is looked at, help, and publishing.
// It never scrolls: where there is no room, words and then buttons give way (kit/giving-way.js).
import { computed, nextTick, ref } from 'vue'

import { useFitting } from '@client/app/fitting.js'
import MenuDrop from '@client/shared/MenuDrop.vue'
import { t } from '@client/shared/texts.js'
import BarButton from './kit/BarButton.vue'
import StudioIcon from './kit/StudioIcon.vue'
import { GIVES_WAY, behindMore, gaveWay } from './kit/giving-way.js'

export default {
  name: 'StudioBar',
  components: { BarButton, MenuDrop, StudioIcon },
  // sides: all there are; current: the key of the open one; side: that one, null while it is made; open: whether something is worked on
  props: { sides: Array, current: String, side: Object, open: Boolean, device: String },
  // go: to a side; ask: for a dialog, by its name; step: 'undo' or 'redo'; look: to the preview or back; device: to look at it as on one
  emits: ['leave', 'go', 'ask', 'step', 'look', 'device'],

  setup(props, { emit, expose }) {
    expose({})
    const bar = ref(null)
    const left = useFitting(bar, () => GIVES_WAY)
    const gone = computed(() => gaveWay(left.value))
    const leaving = { icon: 'back', label: t('Leave'), tip: t('Leave Studio. The draft is kept.'), run: () => emit('leave') }

    const places = computed(() =>
      props.sides.map((one) => {
        const isOn = one.key === props.current
        return { key: one.key, icon: one.icon, label: one.label, isOn, says: { 'aria-current': isOn ? 'page' : null }, run: () => emit('go', one) }
      }),
    )
    const DEVICES = [['desktop', t('On a computer')], ['tablet', t('On a tablet')], ['phone', t('On a phone')]]
    const devices = computed(() => {
      const shown = props.open && props.side.devices ? DEVICES : []
      return shown.map(([key, label]) => ({ key, icon: key, label, isOn: props.device === key, says: { 'aria-pressed': props.device === key }, run: () => emit('device', key) }))
    })
    const looks = computed(() => {
      if (!props.open) {
        return []
      }
      const { looking } = props.side
      return [
        { key: 'look', icon: 'eye', label: looking ? t('Back to editing') : t('Preview'), isOn: looking, run: () => emit('look') },
        { key: 'history', icon: 'clock', label: t('History'), isOn: false, run: () => emit('ask', 'history') },
        { key: 'help', icon: 'question', label: t('Help'), tip: t('Help (?)'), isOn: false, run: () => emit('ask', 'help') },
      ]
    })
    const looksInBar = computed(() => looks.value.filter((one) => one.isOn || !gone.value.has('looks')))

    const drafts = computed(() => props.side.drafts || props.side.draft) // that of the side, or it and another one beside it
    // What the server has of the draft, in words and a sign.
    const kept = computed(() => {
      const { changed, elsewhere, waiting } = drafts.value
      return elsewhere ? { icon: 'question', words: t('Not kept yet') } : waiting ? { icon: 'clock', words: t('Keeping your draft...') } : changed ? { icon: 'tick', words: t('Draft kept. Only you see it.') } : null
    })

    // It is behind "More" where the way back from the preview needs its place.
    const isRedoAway = computed(() => props.open && props.side.looking && gone.value.has('redo'))
    const redo = computed(() => (isRedoAway.value ? [{ key: 'redo', icon: 'redo', label: t('Redo (Ctrl+Y)'), says: { disabled: !drafts.value.undone.length }, run: () => emit('step', 'redo') }] : []))

    const isMenuOpen = ref(false)
    const opener = ref(null)
    // For whoever arranges screens: the server tells nobody else what was made here.
    const made = computed(() => (props.sides.some((one) => one.key === 'screens') ? [{ key: 'made', icon: 'numbers', label: t('Everything made here...'), isOn: false, run: () => emit('ask', 'made') }] : []))
    const more = computed(() => behindMore(gone.value, { redo: redo.value, sides: places.value, devices: devices.value, looks: looks.value, always: made.value }))
    // The keyboard goes back to the button the menu came from.
    const closeMenu = async () => {
      isMenuOpen.value = false
      await nextTick()
      opener.value?.focus()
    }
    // Of a menu that is closed the key is the frame's: it leaves the preview.
    const escape = (event) => {
      if (isMenuOpen.value) {
        event.stopPropagation()
        closeMenu()
      }
    }
    const choose = async (one) => {
      await closeMenu()
      one.run()
    }
    return { bar, drafts, gone, leaving, places, devices, looksInBar, kept, isRedoAway, isMenuOpen, opener, more, escape, choose, t }
  },
}
</script>

<template>
  <!-- What gives way does so inside an element that stays: another child of the bar is new to useFitting, which begins again. -->
  <header ref="bar" class="st-bar" :class="{tight: gone.has('name'), tightest: gone.has('redo')}">
    <BarButton class="quiet st-button st-leave" :act="leaving" :words="!gone.has('places')" />
    <nav class="st-sides"><BarButton v-for="one in gone.has('sides') ? [] : places" :key="one.key" :act="one" :words="!gone.has('places')" /></nav>
    <button v-if="side" type="button" class="quiet st-button st-what" :title="[side.title, t('Choose another one')].filter(Boolean).join('\n')" @click="$emit('ask', 'pick')"><b>{{ side.title || t('Choose') }}</b><small v-if="!gone.has('works')">{{ side.subtitle }}</small><StudioIcon name="down" :size="13" /></button>
    <span class="st-gap" />
    <span v-if="open && kept" class="st-kept" :class="{waiting: drafts.waiting}" :title="kept.words"><StudioIcon :name="kept.icon" :size="14" /><span :class="{'st-unseen': gone.has('kept')}">{{ kept.words }}</span></span>
    <div v-if="open" class="st-again">
      <button type="button" class="quiet st-button" :disabled="!drafts.done.length && !side.pending" :title="t('Undo (Ctrl+Z)')" :aria-label="t('Undo (Ctrl+Z)')" @click="$emit('step', 'undo')"><StudioIcon name="undo" /></button>
      <button v-if="!isRedoAway" type="button" class="quiet st-button" :disabled="!drafts.undone.length" :title="t('Redo (Ctrl+Y)')" :aria-label="t('Redo (Ctrl+Y)')" @click="$emit('step', 'redo')"><StudioIcon name="redo" /></button>
    </div>
    <div class="st-looks"><BarButton v-for="one in gone.has('devices') ? [] : devices" :key="one.key" class="quiet st-button" :act="one" /><BarButton v-for="one in looksInBar" :key="one.key" class="quiet st-button" :act="one" :words="!gone.has('works')" /></div>
    <div class="in-more st-in-more" @keydown.esc="escape"><template v-if="more.length">
      <button ref="opener" type="button" class="quiet st-button" :class="{on: isMenuOpen}" :title="t('More')" :aria-label="t('More')" :aria-expanded="isMenuOpen" @click="isMenuOpen = !isMenuOpen"><StudioIcon name="more" /></button>
      <MenuDrop :open="isMenuOpen" look="st-more-list" role="group" :title="t('More')" :aria-label="t('More')" @close="isMenuOpen = false">
        <span v-for="list in more" :key="list[0].key"><BarButton v-for="one in list" :key="one.key" :act="{...one, run: () => choose(one)}" words /></span>
      </MenuDrop></template></div>
    <button v-if="open" type="button" class="main st-button st-publish" :disabled="!drafts.changed" :title="t('Review and publish')" :aria-label="t('Review and publish')" @click="$emit('ask', 'publish')"><span>{{ gone.has('name') ? t('Publish') : t('Review and publish') }}</span></button>
  </header>
</template>
