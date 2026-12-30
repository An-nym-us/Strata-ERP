<script>
// The gaps between the sections of the page (section-places.js): the plus that adds one there, and the mark where one that is
// dragged, or the next that is added, will stand. And what is offered where nothing stands yet: on an empty page and in an empty
// section. Given `seen`, which is what the canvas draws from (PageCanvas.vue).
import { computed } from 'vue'
import { StudioIcon, t, useSide } from 'studio-kit'

import { gapOf, gapsOf } from './section-places.js'

const LABEL_ROOM = 18 // pixels from the edge of the page that the words of a mark need

export default {
  name: 'SectionGaps',
  components: { StudioIcon },
  props: { seen: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const around = () => ({ inFooter: site.inFooter, main: props.seen.middle, footer: props.seen.parts.find((one) => one.part === 'footer')?.box })
    const isFree = computed(() => !site.language && !props.seen.typing && !props.seen.isDragged && !props.seen.landing && !site.menu)
    const isEmpty = computed(() => !site.draft.page.content.sections.length)

    const nextGap = computed(() => {
      const place = props.seen.isDragged || site.awaited || (isEmpty.value && !site.nextPlace?.inFooter) ? null : site.nextPlace
      return place && gapOf(place, props.seen.sections, around())
    })
    const isNext = ({ inFooter, at }) => inFooter === nextGap.value?.inFooter && at === nextGap.value.at
    // By mouse the gap the pointer is near; by finger, which is near nothing until it presses, those above and below the picked section.
    // Where the next section goes already there is a mark instead.
    const pluses = computed(() => {
      if (!isFree.value || !props.seen.sections.length) {
        return []
      }
      if (!props.seen.byFinger) {
        return props.seen.gap && !isNext(props.seen.gap) ? [props.seen.gap] : []
      }
      const { section, item } = site.picked || {}
      return section && !item ? gapsOf(props.seen.sections, around()).filter((gap) => [gap.after, gap.before].includes(section) && !isNext(gap)) : []
    })
    // Sections without a piece, in the draft and as they are drawn.
    const hollow = computed(() => (isFree.value ? props.seen.sections.filter(({ id, items }) => !items.length && site.sectionOf(id)?.items.length === 0) : []))
    // The words stay on the page where the line is at its edge.
    const markAt = (y, words, height = 0) => {
      const middle = y + (height / 2)
      const label = Math.max(LABEL_ROOM, Math.min(middle, props.seen.height - LABEL_ROOM))
      return { words, isArea: height > 0, style: { top: `${y}px`, ...(height ? { height: `${height}px` } : {}) }, label: { top: `${label - y}px` } }
    }
    // Where what is dragged would stand. The cells of a piece on the grid are drawn by the canvas.
    const landing = computed(() => {
      const place = props.seen.landing
      if (!place || place.part) {
        return null
      }
      const words = place.inFooter ? t('Here, on every page') : t('Here')
      return place.isLine ? markAt(place.y, words) : markAt(place.box.top, words, place.box.bottom - place.box.top)
    })
    // Where something that was pasted will stand once the server has looked at it.
    const awaited = computed(() => {
      const place = site.awaited
      if (!place) {
        return null
      }
      const home = props.seen.sections.find(({ id }) => id === place.section)
      const above = home?.items.find(({ id }) => id === place.above) || home
      const y = place.section ? above?.box.bottom : gapOf(place, props.seen.sections, around())?.y
      return y === undefined ? null : markAt(y, t('Cooking...'))
    })
    const next = computed(() => {
      const gap = nextGap.value
      return gap ? markAt(gap.y, gap.inFooter ? t('The next section goes here, on every page') : t('The next section goes here')) : null
    })
    // The room of an empty page is between its header and its footer.
    const blank = computed(() => {
      const { landing: isHeld, middle: { top, bottom } } = props.seen
      return isEmpty.value && !isHeld && bottom > top ? { top: `${top}px`, height: `${bottom - top}px` } : null
    })
    const plusWords = (gap) => (gap.inFooter ? t('Add a section here, on every page') : t('Add a section here'))
    // The panel offers pieces for the section that is picked.
    const fill = (id) => {
      site.pick(id)
      site.askPieces()
    }
    return { site, pluses, hollow, landing, awaited, next, blank, plusWords, fill, t }
  },
}
</script>

<template>
  <div v-if="blank" class="ws-blank" :style="blank"><b>{{ t('This page is empty') }}</b>
    <template v-if="!site.language"><p>{{ t('Begin with a ready section and change everything in it, or with an empty one.') }}</p>
      <span class="ws-begin" @pointerdown.stop @click.stop @dblclick.stop><button type="button" class="main st-button" @click="site.askSection({inFooter: false, at: 0})">{{ t('Choose a ready section') }}</button>
        <button type="button" class="st-button" @click="site.putSection(site.emptySection(), {inFooter: false, at: 0})">{{ t('Begin with an empty one') }}</button></span></template>
  </div>
  <button v-for="one in hollow" :key="one.id" type="button" class="ws-first ws-plus" :style="{top: `${(one.box.top + one.box.bottom) / 2}px`}" @pointerdown.stop @click.stop="fill(one.id)" @dblclick.stop><StudioIcon name="plus" />{{ t('Put something in') }}</button>
  <div v-for="gap in pluses" :key="`${gap.inFooter} ${gap.at}`" class="ws-gap" :style="{top: `${gap.y}px`}"><button type="button" class="ws-plus" :class="{mirrored: site.fromRight}" :title="plusWords(gap)" :aria-label="plusWords(gap)" @pointerdown.stop @click.stop="site.askSection(gap)" @dblclick.stop><StudioIcon name="plus" />{{ t('Section') }}</button></div>
  <div v-if="next" class="ws-lands" :style="next.style"><b role="status" :style="next.label">{{ next.words }}<button type="button" :title="t('Not here')" :aria-label="t('Not here')" @pointerdown.stop @click.stop="site.nextPlace = null" @dblclick.stop><StudioIcon name="x" :size="14" /></button></b></div>
  <div v-if="landing" class="ws-lands" :class="{area: landing.isArea}" :style="landing.style"><b :style="landing.label">{{ landing.words }}</b></div>
  <div v-if="awaited" class="ws-lands" :style="awaited.style"><b role="status" :style="awaited.label">{{ awaited.words }}</b></div>
</template>
