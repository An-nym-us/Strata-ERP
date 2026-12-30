<script>
// The first look around (tour.js): a strip under the bar with the step somebody is at, and a ring around what it speaks of. The strip has a
// place of its own and the ring lets every press through, so nothing is covered. It never takes the keys by itself.
import { computed, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { t } from '@client/shared/texts.js'
import { ringAround } from './tour.js'
import './help.css'

export default {
  name: 'TourStrip',
  // tour: what useTour() gives; covered: a window or a menu is over everything, so there is no ring
  props: { tour: Object, covered: Boolean },

  setup(props, { expose }) {
    expose({})
    const strip = ref(null)
    const ring = ref(null)
    const look = () => (ring.value = props.covered ? null : ringAround(props.tour.step.at))
    const style = computed(() => Object.fromEntries(Object.entries(ring.value).map(([name, pixels]) => [name, `${pixels}px`])))
    const isLast = computed(() => props.tour.at + 1 === props.tour.steps.length)
    const words = computed(() => {
      const { step, isDone, isHeld } = props.tour
      return isHeld ? t('That is it. Take your time, then press "Next".') : isDone ? t('That is it.') : step.words
    })

    // The ring follows what it is around, wherever that is moved: the page is scrolled, the panel folded, the window made smaller.
    const listening = new AbortController()
    let watching = null
    const watchOver = () => {
      watching.disconnect()
      const thing = document.querySelector(props.tour.step.at)
      ;[strip.value, thing, thing?.closest('.st-canvas')].filter(Boolean).forEach((one) => watching.observe(one))
      look()
    }
    onMounted(() => {
      watching = new ResizeObserver(look)
      addEventListener('scroll', look, { capture: true, passive: true, signal: listening.signal })
      addEventListener('resize', look, { signal: listening.signal })
      watchOver()
    })
    watch(() => [props.tour.at, props.covered], watchOver, { flush: 'post' })
    onBeforeUnmount(() => {
      listening.abort()
      watching.disconnect()
    })
    return { strip, ring, style, isLast, words, t }
  },
}
</script>

<template>
  <section ref="strip" class="st-tour" :class="{done: tour.isDone}" :aria-label="t('A first look around')" @keydown.esc.stop.prevent="tour.leave()">
    <span class="st-tour-dots" role="img" :aria-label="t('Step {0} of {1}', tour.at + 1, tour.steps.length)"><i v-for="(one, at) in tour.steps" :key="one.title" :class="{on: at === tour.at, past: at < tour.at}" /></span>
    <p aria-live="polite"><b>{{ tour.step.title }}</b><span>{{ words }}</span></p>
    <button type="button" class="main st-button" @click="tour.toNext()">{{ isLast ? t('Done') : t('Next') }}</button>
    <button type="button" class="st-button" @click="tour.leave()">{{ t('Leave it') }}</button>
    <div v-if="ring" class="st-tour-ring" :style="style" aria-hidden="true" />
  </section>
</template>
