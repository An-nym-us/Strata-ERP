<script>
// One tile of a dashboard, whatever its kind: it asks for what it shows once it is scrolled to, follows what others save as long as
// its questions are quick ones, and says so when it cannot be read. Another tile does not notice.
import { computed, defineAsyncComponent, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'

import { useLive } from '@client/server/live.js'
import { shownTime, wallOf } from '@client/server/moments.js'
import { and } from '@client/shared/domain.js'
import { t } from '@client/shared/texts.js'
import NumberTile from './NumberTile.vue'
import RecordsTile from './RecordsTile.vue'
import { askedFor, followedFields, knownFields } from './chosen.js'
import { WHY_LOST, addressOf, askedBy, fewAtOnce, questionOf, readTile } from './reading.js'

const SLOW = 1000 // milliseconds: a question that takes longer is not asked again and again
const LIT = 1200 // milliseconds a tile stands out in after its numbers changed

export default {
  name: 'DashboardTile',
  components: { NumberTile, RecordsTile, ChartTile: defineAsyncComponent(() => import('./ChartTile.vue')) }, // with the drawing library, fetched for the first chart
  // picked, aside, narrowed: what a reader chose for the dashboard, as far as it is about this tile (partFor in chosen.js)
  props: { tile: Object, today: Number, menus: Array, go: { type: Function, default: null }, isLost: Boolean, picked: { type: Array, default: () => [] }, aside: { type: Array, default: () => [] }, narrowed: Boolean },

  setup(props, { expose }) {
    expose({})
    const place = ref(null)
    const now = reactive({ said: null, failed: false, asOf: '', lit: false }) // asOf: when it was read, of one that is not followed
    let isInSight = false
    let fields = {}
    let turn = 0 // only the latest reading counts
    let putOut = 0
    let slowest = 0
    const live = useLive()
    const ask = (action, body) =>
      fewAtOnce(async () => {
        const began = performance.now()
        const answer = await live.ask(props.tile.model, action, body, true)
        slowest = Math.max(slowest, performance.now() - began)
        return answer
      })
    function light() {
      clearTimeout(putOut)
      now.lit = true
      putOut = setTimeout(() => {
        now.lit = false
      }, LIT)
    }
    // `isNews`: somebody changed what is shown.
    async function read(isNews = false) {
      turn += 1
      const mine = turn
      slowest = 0
      live.begin()
      try {
        const known = await knownFields(props.tile.model, followedFields(props.tile))
        const said = await readTile(ask, props.tile, known, props.today, props.picked)
        if (mine !== turn) {
          return
        }
        fields = known
        Object.assign(now, { said, failed: false, asOf: '' })
        if (slowest > SLOW) {
          live.begin() // forgets the questions, so that nobody asks them again
          const { hour, minute } = wallOf(Date.now())
          now.asOf = shownTime(hour, minute)
        }
        if (isNews) {
          light()
        }
      } catch {
        if (mine === turn) {
          now.failed = true
        }
      }
    }
    const again = () => {
      now.failed = false
      return read()
    }

    let watching = null
    onMounted(() => {
      if (props.tile.type === 'words') {
        return
      }
      if (typeof window.IntersectionObserver !== 'function') {
        isInSight = true
        read()
        return
      }
      watching = new window.IntersectionObserver((places) => {
        isInSight = places.at(-1).isIntersecting
        if (isInSight && !turn) {
          read()
        }
      })
      watching.observe(place.value)
    })
    // Compared by what they say: each change of a draft makes every tile of it anew, and only one that asks something else is to ask, as
    // is only one that follows what a reader chooses.
    watch([() => askedBy(props.tile), () => props.today, () => askedFor(props.picked)], () => turn && read())
    onBeforeUnmount(() => {
      turn += 1
      clearTimeout(putOut)
      if (watching) {
        watching.disconnect()
      }
    })

    // The records behind the tile, or behind a part of it: in the menu, where this person has an entry for them.
    // Asked as the tile asks, so that they are the ones it counted.
    const trailOf = (words) => [words || props.tile.title || t('Dashboard'), ...(props.picked || []).map((one) => one.words)].join(', ')
    const addressFor = ({ within = [], words = '', record = '' } = {}) => (props.go && now.said ? addressOf(props.menus, props.tile, record ? [] : and(questionOf(props.tile, fields, props.today, props.picked).domain, within), trailOf(words), record) : '')
    const canOpen = computed(() => Boolean(addressFor()))
    const open = (what) => canOpen.value && props.go(addressFor(what))
    const notFollowing = computed(() => (props.aside?.length ? t('Does not follow {0}', props.aside.map((name) => `"${name}"`).join(', ')) : ''))
    live.follow(read, { atOnce: true, skip: () => !isInSight })
    return { place, now, live: live.state, again, canOpen, open, notFollowing, WHY_LOST, t }
  },
}
</script>

<template>
  <section ref="place" class="ds-tile" :class="[tile.type, tile.tone, {lit: now.lit, asked: tile.type !== 'words' && !now.said && !now.failed}]">
    <header v-if="tile.title || now.asOf || notFollowing" class="ds-title"><h2>{{ tile.title }}</h2><small v-if="notFollowing" class="ds-aside" :title="notFollowing">{{ notFollowing }}</small><button v-if="now.asOf" type="button" class="ds-as-of" :title="t('Count again')" @click="again">{{ t('As of {0}', now.asOf) }}</button></header>
    <p v-if="tile.type === 'words'" class="ds-words">{{ tile.text }}</p>
    <div v-else-if="isLost" class="ds-nothing"><b>{{ t('This tile cannot be shown to you') }}</b><span>{{ WHY_LOST }}</span></div>
    <div v-else-if="now.failed" class="ds-nothing" role="alert"><span>{{ t('Could not be read.') }}</span><button v-if="go" type="button" class="btn" @click="again">{{ t('Try again') }}</button></div>
    <div v-else-if="!now.said" class="ds-asked" aria-hidden="true" />
    <NumberTile v-else-if="tile.type === 'number'" :tile="tile" :said="now.said" :narrowed="narrowed" :can-open="canOpen" @open="open" />
    <ChartTile v-else-if="tile.type === 'chart'" :tile="tile" :said="now.said" :can-open="canOpen" @open="open" />
    <RecordsTile v-else :tile="tile" :said="now.said" :lit="live.lit" :can-open="canOpen" @open="open" />
  </section>
</template>
