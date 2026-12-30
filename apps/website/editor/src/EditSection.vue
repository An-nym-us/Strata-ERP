<script>
// The panel for a section: what it stands on, how its words are read on a picture, how high and wide it is and how much room it has;
// and under "More" what else stands behind its words, the room between its pieces, its lower edge, how it comes into view, where it
// is seen and what it is called. A window over the page is as high and wide as windows are: it is not asked about that.
import { computed } from 'vue'
import { PanelNumber, PanelPick, PanelText, StudioIcon, t, useSide } from 'studio-kit'

import IconChoice from './IconChoice.vue'
import MorePart from './MorePart.vue'
import MovementChoice from './MovementChoice.vue'
import PictureChoice from './PictureChoice.vue'
import PictureShade from './PictureShade.vue'
import SectionPlace from './SectionPlace.vue'
import { GAPS, SEEN_ON, STRENGTHS, TINTS } from './choices.js'
import { GROUNDS, coloursOn, driftOf, hintOn, isPaleShade, mixOf, unlessUsual, withDrift, withMix } from './ground.js'
import { STEP_CHOICES, roomOf, stepOf, withRoom, withStep, wordFor } from './section-room.js'

export default {
  name: 'EditSection',
  components: { IconChoice, MorePart, MovementChoice, PanelNumber, PanelPick, PanelText, PictureChoice, PictureShade, SectionPlace, StudioIcon },
  props: { section: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const picture = computed(() => (props.section.background.startsWith('art:') ? props.section.background.slice(4) : ''))
    const set = (more, key = '') => site.setSection(props.section.id, more, key)
    const seenOn = (where) => set({ hide_on: where })
    const mix = computed(() => mixOf(props.section))
    const setMix = (more) => set(withMix(props.section, more))
    const setMixWay = (way) => setMix({ mix_way: way })
    const setMixStrength = (strength) => setMix({ mix_by: strength })
    const setShapeColour = (colour) => set({ figure_in: colour })
    const setShapeSide = (place) => set({ figure_at: place })
    const drift = computed(() => driftOf(props.section))
    const tints = computed(() => [['', t('No')], ...coloursOn(props.section.background, mix.value.mix)])
    const mixHint = computed(() => hintOn(props.section.background, props.section.mix, site.unreadable)) // `fades` is drawn as ever
    // What stands behind the words, or null.
    const shape = computed(() => {
      const { background, figure, figure_in: colour = 'second' } = props.section
      return figure ? { colour, colours: coloursOn(background, colour), hint: hintOn(background, colour, site.unreadable) } : null
    })
    const room = computed(() => (props.section.window ? props.section.room || 'normal' : roomOf(props.section)))
    const roomHint = computed(() => (room.value ? '' : t('Above: {0}. Below: {1}.', ...['above', 'below'].map((side) => wordFor(stepOf(props.section, side))))))
    const setRoom = (words) => set(withRoom(words))
    // The room of one side alone. A list gives a text.
    const roomBeside = computed(() => [['above', t('Room above')], ['below', t('Room below')]].map(([side, label]) => ({ side, label, step: stepOf(props.section, side), set: (step) => set(withStep(props.section, side, Number(step))) })))
    const setApart = (gap) => set({ apart: unlessUsual(gap, 'usual') })
    // The colour of the shade, or null where there is none.
    const shade = computed(() => {
      const { ink, shade: strength, shade_in: colour = '' } = props.section
      if (!picture.value || strength === 'none') {
        return null
      }
      const hint = isPaleShade(props.section, site.theme()) ? t('Words are hard to read on this colour. Another one, or more shade, is better.') : ''
      return { colour, colours: [['', ink === 'dark' ? t('White') : t('Black')], ...TINTS], hint }
    })
    const setShadeColour = (colour) => set({ shade_in: unlessUsual(colour) })
    const sides = computed(() => [['end', site.fromRight ? t('Left') : t('Right')], ['start', site.fromRight ? t('Right') : t('Left')], ['both', t('Both')]])
    // What of "More" this section uses, as the panel calls it.
    const used = computed(() => {
      const { figure, pattern, edge, window: opens, appear, hide_on: hidden, apart, shade_in: shadeColour } = props.section
      const kinds = [[shade.value && shadeColour, t('Colour of the shade')], [picture.value ? drift.value : mix.value.mix, picture.value ? t('When the page moves') : t('Runs into another colour')], [!picture.value && figure, t('Shape behind the words')], [pattern, t('Pattern on it')], [!room.value, t('Room above and below')], [!opens && apart, t('Room between the pieces')], [!opens && edge, t('Lower edge')], [!opens && appear, t('When it comes into view')], [opens, t('Where it is shown')], [hidden, t('Seen')]]
      return kinds.flatMap(([isUsed, words]) => (isUsed ? [words] : []))
    })
    const ROOMS = [['small', t('Little')], ['normal', t('Usual')], ['large', t('Much')]]
    const EDGES = [['', t('Straight')], ['wave', t('Wave')], ['slant', t('Slant')], ['hills', t('Hills')]]
    const WAYS = [['down', t('Downwards')], ['corner', t('From the corner')], ['middle', t('From the middle')]]
    const FIGURES = [['blobs', t('Blobs')], ['rings', t('Rings')], ['arcs', t('Arcs')], ['leaves', t('Leaves')], ['steps', t('Steps')], ['rays', t('Rays')]]
    const DRIFTS = [['', t('Moves along')], ['little', t('A little slower')], ['much', t('Much slower')], ['still', t('Stays where it is')]]
    const PATTERNS = [['', t('None')], ['dots', t('Dots')], ['lines', t('Lines')], ['squares', t('Squares')], ['zigzag', t('Zigzag')], ['rings', t('Rings')]]
    const WINDOWS = [['', t('On the page')], ['wait', t('In a window, after a while')], ['end', t('In a window, near the end of the page')], ['link', t('In a window, when a link to it is clicked')], ['age', t('In a window that has to be agreed to first')]]
    const HINTS = {
      wait: t('Who closed it does not see it again until its words change.'),
      end: t('Who closed it does not see it again until its words change.'),
      link: t('Let a button or a link on this page lead to this section.'),
      age: t('The page is seen after a click on the first button. It asks, but it proves nothing about anybody\'s age.'),
    }
    return { room, roomHint, setRoom, roomBeside, setApart, shade, setShadeColour, GAPS, STEP_CHOICES, site, picture, set, seenOn, mix, setMix, setMixWay, setMixStrength, setShapeColour, setShapeSide, drift, withDrift, tints, mixHint, shape, sides, used, PATTERNS, WINDOWS, HINTS, GROUNDS, ROOMS, EDGES, WAYS, FIGURES, DRIFTS, SEEN_ON, STRENGTHS, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon name="section" :size="20" /><b>{{ section.name || t('Section') }}</b><span v-if="site.inFooter(section.id)" class="st-kind">{{ t('on every page') }}</span></header>
  <PanelPick :label="t('Background')" :choices="GROUNDS" :model-value="section.background" @update:model-value="set({background: $event})" />
  <PictureChoice :label="t('Or a picture')" :model-value="picture" @update:model-value="set({background: `art:${$event}`})" />
  <PictureShade v-if="picture" :section="section" />
  <SectionPlace v-if="!section.window" :section="section" />
  <PanelPick :label="t('Room above and below')" :choices="ROOMS" :hint="roomHint" :model-value="room" @update:model-value="setRoom" />
  <button type="button" class="st-button" @click="site.keepSection(section)"><StudioIcon name="section" />{{ t('Keep it for other pages') }}</button>
  <MorePart :used="used">
    <PanelPick v-if="shade" listed :label="t('Colour of the shade')" :choices="shade.colours" :hint="shade.hint" :model-value="shade.colour" @update:model-value="setShadeColour" />
    <PanelPick v-if="picture" listed :label="t('When the page moves')" :choices="DRIFTS" :hint="drift ? t('On a phone the picture stands below the words and moves along.') : ''" :model-value="drift" @update:model-value="set(withDrift($event))" />
    <template v-else><PanelPick listed :label="t('Runs into another colour')" :choices="tints" :hint="mixHint" :model-value="mix.mix" @update:model-value="setMix({mix: $event})" />
      <template v-if="mix.mix"><PanelPick listed :label="t('Which way')" :choices="WAYS" :model-value="mix.mix_way" @update:model-value="setMixWay" />
        <PanelPick :label="t('How strongly')" :choices="STRENGTHS" :model-value="mix.mix_by" @update:model-value="setMixStrength" /></template>
      <IconChoice :label="t('Shape behind the words')" :figures="FIGURES" :model-value="section.figure || ''" @update:model-value="set({figure: $event})" />
      <template v-if="shape"><PanelPick :label="t('Its colour')" :choices="shape.colours" :hint="shape.hint" :model-value="shape.colour" @update:model-value="setShapeColour" />
        <PanelPick :label="t('Its side')" :choices="sides" :hint="section.figure_at === 'both' ? t('On a phone one of them is shown.') : ''" :model-value="section.figure_at || 'end'" @update:model-value="setShapeSide" /></template></template>
    <PanelPick listed :label="t('Pattern on it')" :choices="PATTERNS" :model-value="section.pattern || ''" @update:model-value="set({pattern: $event})" />
    <template v-if="!section.window"><PanelPick v-for="one in roomBeside" :key="one.side" listed :label="one.label" :choices="STEP_CHOICES" :model-value="one.step" @update:model-value="one.set" />
      <PanelPick :label="t('Room between the pieces')" :choices="GAPS" :model-value="section.apart || 'usual'" @update:model-value="setApart" />
      <PanelPick :label="t('Lower edge')" :choices="EDGES" :model-value="section.edge || ''" @update:model-value="set({edge: $event})" />
      <MovementChoice :of="section" /></template>
    <PanelPick listed :label="t('Where it is shown')" :choices="WINDOWS" :model-value="section.window || ''" @update:model-value="set({window: $event})" />
    <template v-if="section.window"><p class="st-hint">{{ HINTS[section.window] }}</p>
      <PanelNumber v-if="section.window === 'wait'" slides unit=" s" :label="t('After')" :most="60" :model-value="section.wait || 0" @update:model-value="set({wait: $event}, 'wait')" />
      <template v-if="section.window === 'age'"><PanelText :label="t('Button to agree')" :placeholder="t('I am old enough')" :model-value="section.yes || ''" @update:model-value="set({yes: $event}, 'yes')" /><PanelText :label="t('Button to leave')" :placeholder="t('Leave')" :model-value="section.no || ''" @update:model-value="set({no: $event}, 'no')" /></template></template>
    <PanelPick listed :label="t('Seen')" :choices="SEEN_ON" :model-value="section.hide_on || ''" @update:model-value="seenOn" />
    <PanelText :label="t('What you call it')" :model-value="section.name || ''" :hint="t('For you, and for links that lead to it. Visitors do not see it.')" @update:model-value="set({name: $event}, 'name')" />
  </MorePart>
</template>
