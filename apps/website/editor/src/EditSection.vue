<script>
// The panel for a section: what it stands on, its room and lower edge, how it comes into view and where it is seen.
import { computed } from 'vue'
import { PanelNumber, PanelPart, PanelPick, PanelSwitch, PanelText, StudioIcon, attempt, notify, t, useSide } from 'studio-kit'

import PictureChoice from './PictureChoice.vue'
import { SEEN_ON } from './choices.js'

export default {
  name: 'EditSection',
  components: { PanelNumber, PanelPart, PanelPick, PanelSwitch, PanelText, PictureChoice, StudioIcon },
  props: { section: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const picture = computed(() => (props.section.background.startsWith('art:') ? props.section.background.slice(4) : ''))
    const set = (more, key = '') => site.setSection(props.section.id, more, key)
    const seenOn = (where) => set({ hide_on: where })
    const keep = () =>
      attempt(async () => {
        await site.keepSection(props.section)
        notify(t('Kept. You find it under "Yours" when you add a section, on every page.'), 'ok')
      })
    const GROUNDS = [['ground', t('Page')], ['soft', t('Soft')], ['main', t('Main')], ['spark', t('Bright')], ['dark', t('Dark')]]
    const ROOMS = [['small', t('Little')], ['normal', t('Usual')], ['large', t('Much')]]
    const EDGES = [['', t('Straight')], ['wave', t('Wave')], ['slant', t('Slant')], ['hills', t('Hills')]]
    const APPEARS = [['', t('Stands still')], ['rise', t('Rises')], ['fade', t('Fades in')], ['side', t('From the side')]]
    const INKS = [['light', t('Light')], ['dark', t('Dark')]]
    const PATTERNS = [['', t('None')], ['dots', t('Dots')], ['lines', t('Lines')], ['squares', t('Squares')], ['zigzag', t('Zigzag')], ['rings', t('Rings')]]
    const WINDOWS = [['', t('On the page')], ['wait', t('In a window, after a while')], ['end', t('In a window, near the end of the page')], ['link', t('In a window, when a link to it is clicked')], ['age', t('In a window that has to be agreed to first')]]
    const HINTS = {
      wait: t('Who closed it does not see it again until its words change.'),
      end: t('Who closed it does not see it again until its words change.'),
      link: t('Let a button or a link on this page lead to this section.'),
      age: t('The page is seen after a click on the first button. It asks, but it proves nothing about anybody\'s age.'),
    }
    return { site, picture, set, seenOn, keep, PATTERNS, WINDOWS, HINTS, GROUNDS, ROOMS, EDGES, APPEARS, INKS, SEEN_ON, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon name="section" :size="20" /><b>{{ section.name || t('Section') }}</b><span v-if="site.inFooter(section.id)" class="st-kind">{{ t('on every page') }}</span></header>
  <PanelPick :label="t('Background')" :choices="GROUNDS" :model-value="section.background" @update:model-value="set({background: $event})" />
  <PictureChoice :label="t('Or a picture')" :model-value="picture" @update:model-value="set({background: `art:${$event}`})" />
  <template v-if="picture"><PanelPick :label="t('Words on the picture')" :choices="INKS" :model-value="section.ink || 'light'" @update:model-value="set({ink: $event})" />
    <PanelSwitch :label="t('The picture stays while the page moves')" :model-value="Boolean(section.still)" @update:model-value="set({still: $event})" /></template>
  <PanelPick listed :label="t('Pattern on it')" :choices="PATTERNS" :model-value="section.pattern || ''" @update:model-value="set({pattern: $event})" />
  <PanelSwitch v-if="!picture" :label="t('Its colour changes towards the bottom')" :model-value="Boolean(section.fades)" @update:model-value="set({fades: $event})" />
  <PanelPick :label="t('Room above and below')" :choices="ROOMS" :model-value="section.room || 'normal'" @update:model-value="set({room: $event})" />
  <PanelPick listed :label="t('Where it is shown')" :choices="WINDOWS" :model-value="section.window || ''" @update:model-value="set({window: $event})" />
  <template v-if="section.window"><p class="st-hint">{{ HINTS[section.window] }}</p>
    <PanelNumber v-if="section.window === 'wait'" slides unit=" s" :label="t('After')" :most="60" :model-value="section.wait || 0" @update:model-value="set({wait: $event}, 'wait')" />
    <template v-if="section.window === 'age'"><PanelText :label="t('Button to agree')" :placeholder="t('I am old enough')" :model-value="section.yes || ''" @update:model-value="set({yes: $event}, 'yes')" /><PanelText :label="t('Button to leave')" :placeholder="t('Leave')" :model-value="section.no || ''" @update:model-value="set({no: $event}, 'no')" /></template></template>
  <PanelPick v-if="!section.window" :label="t('Lower edge')" :choices="EDGES" :model-value="section.edge || ''" @update:model-value="set({edge: $event})" />
  <PanelPick v-if="!section.window" listed :label="t('When it comes into view')" :choices="APPEARS" :model-value="section.appear || ''" @update:model-value="set({appear: $event})" />
  <PanelPick listed :label="t('Seen')" :choices="SEEN_ON" :model-value="section.hide_on || ''" @update:model-value="seenOn" />
  <button type="button" class="st-button" @click="keep"><StudioIcon name="section" />{{ t('Keep it for other pages') }}</button>
  <PanelPart :title="t('Name')" folded><PanelText :label="t('What you call it')" :model-value="section.name || ''" :hint="t('For you, and for links that lead to it. Visitors do not see it.')" @update:model-value="set({name: $event}, 'name')" /></PanelPart>
</template>
