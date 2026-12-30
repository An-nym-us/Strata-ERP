<script>
// The glass itself, drawn over what is arranged: what is pointed at, changed, locked and picked, what is not shown for the record it is
// drawn with, and where a thing would land. On a screen what is picked has its bar beside it.
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import BesideThing from './BesideThing.vue'

const [WORDS, WIDE] = [170, 420] // pixels: of what is said of a pale thing, and of a thing that has room for it and for the bar

export default {
  name: 'PointingGlass',
  components: { BesideThing, StudioIcon },
  // pointing: what usePointing gives (pointing.js)
  props: { pointing: Object },

  setup(_props, { expose }) {
    expose({})
    const lockTitle = (lines) => lines.map((line) => t('{0} decides this after Studio: {1}', line.app, line.words)).join('\n')
    // Where it is said of a small one: beside it, on the side where there is room.
    const sideOf = ({ left, right }) => (right - left >= WIDE ? '' : left >= WORDS ? 'at-left' : 'at-right')
    return { side: useSide(), lockTitle, sideOf, t }
  },
}
</script>

<template>
  <div v-if="side.looking" class="st-glass" />
  <div v-else class="st-glass" @pointermove="pointing.point" @pointerleave="pointing.leave" @pointerdown.prevent="pointing.press" @click="pointing.tap" @touchmove="pointing.hold" @contextmenu="pointing.callMenu">
    <div v-for="(box, nth) in pointing.pale" :key="`pale ${nth}`" class="st-pale" :style="pointing.frame(box)">
      <span v-if="box === pointing.over || box === pointing.pickedBox" :class="sideOf(box)"><StudioIcon name="clock" :size="12" />{{ t('Not shown for this record') }}</span><span v-else><StudioIcon name="clock" :size="12" /></span>
    </div>
    <div v-if="pointing.over" class="st-over" :style="pointing.frame(pointing.over)" />
    <div v-for="mark in pointing.marks" :key="mark.key" class="st-changed" :style="pointing.frame(mark.box)" :title="mark.kept.length ? t('Only for {0}', mark.kept.map(side.roleName).join(', ')) : ''"><StudioIcon v-if="mark.kept.length" name="lock" :size="13" /></div>
    <div v-for="(box, nth) in pointing.few" :key="`few ${nth}`" class="st-few" :style="pointing.frame(box)"><StudioIcon name="lock" :size="13" /></div>
    <div v-for="lock in pointing.locks" :key="lock.key" class="st-locked" :class="{showing: side.showingLater}" :style="pointing.frame(lock.box)" :title="lockTitle(lock.lines)"><span><StudioIcon name="lock" :size="11" />{{ lock.lines[0].app }}</span></div>
    <div v-if="pointing.pickedBox" class="st-picked" :class="{loose: pointing.canDrag}" :style="pointing.frame(pointing.pickedBox)" />
    <div v-if="pointing.landing" class="st-landing" :style="pointing.landing.line" />
  </div>
  <BesideThing v-if="!side.looking && side.kind !== 'document'" :pointing="pointing" />
</template>
