<script>
// The page as a visitor sees it, in a frame of its own where nothing of it can run or be reached by keyboard, with a sheet of
// glass over it: what is under the pointer is outlined, a click picks it, dragging moves it on the grid, its edges resize it, a second
// click opens its words to type in, and the right button of the mouse or a long press opens its menu. Here it is put together and
// drawn; the work is in on-the-page.js (what is where), picking.js, typing-on-page.js and movement-on-page.js.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, shallowReactive } from 'vue'
import { t, useSide } from 'studio-kit'

import PickedThing from './PickedThing.vue'
import PictureDrops from './PictureDrops.vue'
import PictureWindow from './PictureWindow.vue'
import SectionGaps from './SectionGaps.vue'
import SectionRoom from './SectionRoom.vue'
import WordsOnPage from './WordsOnPage.vue'
import { useMovement } from './movement-on-page.js'
import { styleOf, usePage } from './on-the-page.js'
import { usePicking } from './picking.js'
import { useTyping } from './typing-on-page.js'

export default {
  name: 'PageCanvas',
  components: { PickedThing, PictureDrops, PictureWindow, SectionGaps, SectionRoom, WordsOnPage },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const frame = ref(null)
    const glass = ref(null)
    const seen = shallowReactive({ height: 600, middle: { left: 0, top: 0, right: 0, bottom: 0 }, sections: [], parts: [], over: null, landing: null, near: '', typing: null, gap: null, isDragged: false, byFinger: false })
    // review: a drawn page is of the editor's origin, and only its frame's sandbox keeps it from running: every way content gets in
    const first = site.html // the frame's document; later ones are put into it, so that nothing flickers
    const page = usePage({ site, seen, frame, glass })
    const { at, pieceDrag, sectionDrag, point, leave, press, tap, hold, pull, take, callMenu, pickedBox, canStretch, near } = usePicking({ site, seen, glass, page })
    const { type, say, typed } = useTyping({ site, seen, page, at })
    const open = (event) => site.looking || event.target.closest('.st-thing-bar') || type(event) // two presses on the bar are its own
    const { showMovement, endMovement } = useMovement({ site, page })
    // The picked section whose room can be pulled at: none where a piece in it is picked, or where it opens as a window.
    const roomy = computed(() => {
      const section = site.picked?.section && !site.picked.item ? site.pickedSection() : null
      const shown = section && !section.window && seen.sections.find((one) => one.id === section.id)
      return shown ? { section, box: shown.box, narrow: shown.columns < 2 } : null
    })
    // What the panel asks of the canvas, as long as there is one.
    Object.assign(site, { shapeOnPage: page.shapeOnPage, dragPiece: pieceDrag, sectionDrag, typeIn: type, showMovement })

    let watching = null
    onMounted(() => {
      watching = new ResizeObserver(async () => {
        await nextTick()
        page.measure()
      })
      watching.observe(frame.value)
    })
    onBeforeUnmount(() => {
      watching.disconnect()
      endMovement()
      Object.assign(site, { shapeOnPage: null, dragPiece: null, sectionDrag: null, typeIn: null, showMovement: null })
    })
    const loaded = () => {
      // The stylesheet and the drawings change how high the page is.
      watching.observe(page.inside().documentElement)
      page.take(site.html)
    }
    return { site, frame, glass, seen, page, roomy, first, loaded, point, leave, press, tap, hold, pull, take, callMenu, open, pickedBox, canStretch, near, styleOf, say, typed, t }
  },
}
</script>

<template>
  <div class="ws-page" :style="{height: `${seen.height}px`}">
    <iframe ref="frame" inert scrolling="no" sandbox="allow-same-origin" :srcdoc="first" :title="site.title" @load="loaded" />
    <div ref="glass" class="st-glass" :class="{still: site.looking}" @pointermove="site.looking || point($event)" @pointerleave="leave" @pointerdown="press" @click="tap" @touchmove="hold" @dblclick="open" @contextmenu="callMenu">
      <template v-if="!site.looking">
        <div v-if="near" class="st-columns" :style="styleOf(near.grid)"><i v-for="at in 12" :key="at" /></div>
        <div v-if="seen.over" class="st-over" :style="styleOf(seen.over)" />
        <div v-if="pickedBox && !seen.typing" class="st-picked" :class="{mirrored: site.fromRight, loose: canStretch && !site.language}" :style="styleOf(pickedBox)">
          <template v-if="canStretch"><b class="e st-pull" :title="t('Pull to make it wider')" @pointerdown.stop.prevent="pull($event, true, false)" /><b class="s st-pull" :title="t('Pull to make it higher')" @pointerdown.stop.prevent="pull($event, false, true)" /><b class="se st-pull" @pointerdown.stop.prevent="pull($event, true, true)" /></template></div>
        <SectionRoom v-if="roomy && !seen.typing" v-bind="roomy" />
        <SectionGaps :seen="seen" /><PictureDrops :seen="seen" :page="page" /><PickedThing :seen="seen" :page="page" :box="pickedBox" @take="take" />
        <div v-if="seen.landing?.part" class="st-cells" :style="styleOf(seen.landing.box)" />
        <WordsOnPage v-if="seen.typing" :typing="seen.typing" :place="styleOf(seen.typing.box)" @said="say" @done="typed" />
      </template>
    </div>
    <PictureWindow v-if="site.pictureFor" />
  </div>
</template>
