<script>
// One record in a row of a Gantt chart: its bar, which slides while it or what it waits for is moved; under it the thin bar
// of the first plan; beside it, in an outline, where the forecast puts it; and what is wrong said in words with a sign,
// never by the colour alone. Each bar follows its own record's move, so that a thousand others are not drawn anew.
import { computed, inject } from 'vue'

import { placeIn, spanText } from './timeline.js'
import { toneOf } from './plan.js'
import { t } from '../shared/texts.js'
import FieldValue from '../fields/FieldValue.vue'

const WORDS_FIT = 104 // a bar narrower than this has what is wrong beside it, not in it
const ENDS_FIT = 32 // a narrower bar is only moved: with a handle at each end there would be nothing left to hold it by
const GHOST_FITS = 78 // so much of an outline must stand clear of its bar for the words to stand in it

// Whether the words stand beside a bar this wide: not where an outline takes that place, unless it begins with the bar.
export const besideOf = (width, { trouble, ghost }) => Boolean(trouble) && width < WORDS_FIT && (!ghost || trouble.kind === 'late')

export default {
  name: 'GanttBar',
  components: { FieldValue },
  // forecast puts it, trouble: { kind, text } (plan.js troubleOf), done }; chained: in the chain that is marked; faded: not in it
  props: { bar: Object, row: Object, look: Object, chained: Boolean, faded: Boolean },

  setup(props, { expose }) {
    expose({})
    const { moving, drag, sizes, window, width, parts, fields, times, second, movable, mayLink, pick, openCard, pressKey, settle, drawLink } = inject('gantt')
    const event = computed(() => props.bar.event)
    const place = (span) => span && placeIn(window.value, width.value, span, sizes.least)
    const to = computed(() => moving.get(event.value.id))
    const picked = computed(() => drag.key === props.bar.key || (drag.id === event.value.id && !drag.key))
    const here = computed(() => (to.value ? place(to.value) : props.bar.away ? null : props.bar))
    const laneTop = computed(() => sizes.head + sizes.pad + (props.bar.lane * sizes.lane))
    // The one picked up goes to the row it is over; the others stay in theirs.
    const top = computed(() => laneTop.value + (drag.key === props.bar.key && drag.row ? drag.row.top - props.row.top : 0))
    const px = (at) => ({ left: `${at.left}px`, width: `${at.width}px` })
    const firstAt = computed(() => place(props.look.first))
    const ghostAt = computed(() => (drag.id || props.faded ? null : place(props.look.ghost))) // what a move does to the forecast is known once it is saved
    const inGhost = computed(() => {
      const { trouble } = props.look
      const clear = ghostAt.value && here.value && ghostAt.value.left + ghostAt.value.width - Math.max(ghostAt.value.left, here.value.left + here.value.width)
      return trouble && trouble.kind !== 'late' && here.value && here.value.width < WORDS_FIT && clear > GHOST_FITS ? trouble.short : ''
    })
    const progress = computed(() => (parts.progress ? Math.min(100, Math.max(0, Number(event.value.record[parts.progress]) || 0)) : 0))
    const name = computed(() => event.value.record.name || `#${event.value.id}`)
    const said = computed(() => [name.value, spanText(event.value), ...(props.look.trouble ? [props.look.trouble.text] : []), ...(props.look.done ? [t('Done')] : [])].join('\n'))
    // What the pointer reads over a bar: also the keys that move it.
    const hint = computed(() => (movable ? `${said.value}\n${t('Shift and ← or → move it, Alt and ← or → move its end.')}` : said.value))
    const beside = computed(() => here.value && !to.value && besideOf(here.value.width, props.look))
    const trouble = computed(() => (to.value ? null : props.look.trouble))
    const isOpen = computed(() => Boolean(times.data.open) && times.data.open.event.id === event.value.id)
    const middle = computed(() => props.row.top + laneTop.value + (sizes.bar / 2))
    return { sizes, drag, width, pick, openCard, pressKey, settle, drawLink, event, to, picked, here, top, laneTop, px, firstAt, ghostAt, inGhost, progress, name, said, hint, beside, isOpen, middle, trouble, second, movable, mayLink, fields, WORDS_FIT, ENDS_FIT, toneOf, t }
  },
}
</script>

<template>
  <i v-if="firstAt" class="gantt-first" :class="{begins: firstAt.begins, ends: firstAt.ends, faded}" :style="{...px(firstAt), top: `${laneTop + sizes.bar + 3}px`}" aria-hidden="true" />
  <i v-if="to && !bar.away" class="gantt-was" :style="{...px(bar), top: `${laneTop}px`, height: `${sizes.bar}px`}" aria-hidden="true" />
  <span v-if="ghostAt" class="gantt-ghost" :class="`tint-${look.tint}`" :style="{...px(ghostAt), top: `${laneTop}px`, height: `${sizes.bar}px`}" aria-hidden="true"><span v-if="bar.away" class="gantt-ghost-name">{{ name }}</span><span v-else-if="inGhost" class="gantt-ghost-words">{{ inGhost }}</span></span>
  <button
    v-if="here" class="gantt-bar time-event" :class="[`tint-${look.tint}`, trouble ? toneOf(trouble) : '', {begins: here.begins, ends: here.ends, sliding: to, picked: to && picked, grab: movable, on: isOpen, done: look.done, chained, faded}]" type="button" :data-id="event.id" :data-key="bar.key"
    :style="{...px(here), top: `${top}px`, height: `${sizes.bar}px`}" :title="to ? null : hint" :aria-label="said.replaceAll('\n', ', ')" :aria-keyshortcuts="movable ? 'Shift+ArrowLeft Shift+ArrowRight Alt+ArrowLeft Alt+ArrowRight' : null" @pointerdown.stop="pick($event, bar, row)" @click.stop="openCard(event, $event)" @keydown="pressKey($event, bar)" @blur="settle"
  >
    <span v-if="progress" class="gantt-done" :style="{width: `${progress}%`}" />
    <span v-if="trouble" class="gantt-sign" aria-hidden="true" />
    <span class="gantt-text"><span class="what">{{ name }}</span>
      <span v-if="trouble && here.width >= WORDS_FIT" class="gantt-trouble more">{{ trouble.short }}</span>
      <span v-else-if="!trouble && here.width > 90 && second.length" class="more"><FieldValue v-for="node in second" :key="node.attrs.name" :field="fields[node.attrs.name]" :attrs="node.attrs" :value="event.record[node.attrs.name]" :record="event.record" /></span></span>
    <i v-if="movable && here.begins && here.width >= ENDS_FIT" class="start stretch" @pointerdown.stop="pick($event, bar, row, 'start')" />
    <i v-if="movable && here.ends && here.width >= ENDS_FIT" class="stretch" @pointerdown.stop="pick($event, bar, row, 'end')" />
    <i v-if="mayLink && here.begins" class="gantt-dot start" :title="t('Waits for...')" @pointerdown.stop="drawLink($event, bar, middle, false)" />
    <i v-if="mayLink && here.ends" class="gantt-dot" :title="t('What waits for it...')" @pointerdown.stop="drawLink($event, bar, middle, true)" />
  </button>
  <span v-if="beside" class="gantt-beside" :class="toneOf(trouble)" :style="{left: `${here.left + here.width + 6}px`, top: `${laneTop}px`, height: `${sizes.bar}px`}" aria-hidden="true">{{ trouble.short }}</span>
  <span v-if="to && picked && here && drag.text" class="gantt-says" :class="{left: here.left > width / 2}" :style="{top: `${top + sizes.bar + 6}px`, ...here.left > width / 2 ? {right: `${width - here.left - here.width}px`} : {left: `${here.left}px`}}">{{ drag.text }}</span>
</template>
