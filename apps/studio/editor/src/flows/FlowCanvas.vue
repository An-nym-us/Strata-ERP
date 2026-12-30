<script>
// The automation as cards from top to bottom, and above it the button that tries it: the cards on the way light up one after the
// other, and the same is said in words beneath. A card is picked by a click, and dragged to the place that opens for it.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { reducedMotion } from '@client/shared/motion.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import Many2oneField from '@client/fields/Many2oneField.vue'
import { takeUp } from '../kit/dragging.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import FlowCard from './FlowCard.vue'
import FlowSteps from './FlowSteps.vue'
import { nearestSpot } from './landing.js'

export default {
  name: 'FlowCanvas',
  components: { Many2oneField, DialogBox, FlowCard, FlowSteps, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const room = ref(null)
    const landing = ref('')

    // What takeUp() needs to drag a step: { id } of one there is, or { kind } of a new one.
    const dragStep = (dragged, name) => {
      let place = null
      // Which places are open to it does not change while it is dragged; where they are does, as the page is scrolled.
      const spots = [...room.value.querySelectorAll('.fl-spot')].map((element) => ({ element, place: { list: element.dataset.list, at: Number(element.dataset.at) } })).filter((spot) => board.canStand(dragged, spot.place))
      return {
        name,
        scroll: room.value.closest('.st-canvas'),
        move(event) {
          place = nearestSpot(spots.map((spot) => ({ place: spot.place, box: spot.element.getBoundingClientRect() })), event)
          landing.value = place ? `${place.list}/${place.at}` : ''
        },

        drop() {
          if (place && dragged.id) {
            board.move(dragged.id, place)
          } else if (place) {
            board.add(dragged.kind, place)
          }
        },

        end: () => (landing.value = ''),
      }
    }
    board.dragStep = dragStep
    const cardAt = (event) => event.target.closest('[data-card]')?.dataset.card || ''
    const choose = (event) => !board.looking && board.pick(cardAt(event))
    function press(event) {
      choose(event)
      if (board.step && !board.looking) {
        takeUp(event, dragStep({ id: board.picked }, board.calledSo(board.step)))
      }
    }

    const cardOf = (id) => room.value?.querySelector(`[data-card="${id}"]`)
    const show = (card) => card?.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: reducedMotion() ? 'auto' : 'smooth' })
    // The keyboard stays on the card that is picked.
    watch(() => board.picked, async (id) => {
      const wasOnCard = document.activeElement?.closest?.('[data-card]')
      await nextTick()
      const card = cardOf(id)
      if (wasOnCard && card) {
        card.focus({ preventScroll: true })
      }
      show(card)
    })
    watch(() => board.lit, (lit) => lit && show(cardOf(board.result?.path[lit - 1]?.id)))

    const isTried = computed(() => Boolean(board.result) && board.lit >= board.result.path.length)
    const tryIt = () => board.askUnsaid() || (board.subject ? board.tryOn() : (board.asking = 'record'))
    const take = (record) => {
      if (record) {
        board.asking = ''
        board.tryOn({ id: record.id, name: record.name })
      }
    }
    const found = computed(() => ({ model: board.model })) // what is looked for in the window that asks for a record
    onMounted(() => show(cardOf(board.picked)))
    onBeforeUnmount(() => {
      board.forget()
      board.dragStep = null
    })
    return { board, room, landing, press, choose, isTried, tryIt, take, found, t }
  },
}
</script>

<template>
  <div class="fl-canvas">
    <header class="fl-top"><h1>{{ board.title }}</h1>
      <button v-if="board.subject" type="button" class="quiet st-button" :title="t('Try it on another one')" @click="board.asking = 'record'"><StudioIcon name="form" /><b>{{ board.subject.name }}</b></button>
      <button type="button" class="main st-button" :disabled="board.trying || !board.flow.steps.length" @click="tryIt"><StudioIcon name="play" /><b>{{ board.trying ? t('Trying...') : t('Try it') }}</b></button></header>
    <div ref="room" class="fl-room" :class="{tried: board.result, landing}" @pointerdown="press" @click="choose">
      <FlowCard />
      <FlowSteps :steps="board.flow.steps" :landing="landing" />
      <p v-if="!board.flow.steps.length" class="fl-blank"><b>{{ t('Nothing happens yet') }}</b>{{ t('Drag a step to this place, or click one.') }}</p>
    </div>
    <section class="fl-said" aria-live="polite">
      <ol v-if="board.triedLines.length"><li v-for="(line, at) in board.triedLines" :key="at" :class="board.result.path[at].how">{{ line }}</li></ol>
      <template v-if="isTried"><article v-for="letter in board.letters" :key="letter.step" class="fl-letter"><small>{{ letter.head }}</small><b v-if="letter.subject">{{ letter.subject }}</b><p>{{ letter.text }}</p></article>
        <p class="fl-only"><StudioIcon name="tick" />{{ t('Only tried: nothing was changed or sent.') }}</p></template>
    </section>
    <DialogBox v-if="board.asking === 'record'" :title="t('Try it on which one?')" @close="board.asking = ''">
      <p class="st-hint">{{ t('It is only tried: nothing in the record is changed, and nobody hears of it.') }}</p>
      <div class="st-finds st-row"><Many2oneField :field="found" :model-value="null" :placeholder="t('Type to find one')" @update:model-value="take" /></div>
    </DialogBox>
  </div>
</template>
