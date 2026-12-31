<script>
// One tile of a dashboard, whatever its kind: it asks for what it shows once it is scrolled to, follows what others save as long as
// its questions are quick ones, and says so when it cannot be read. Another tile does not notice.
import { computed, defineAsyncComponent, markRaw, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'

import { useLive } from '@client/server/live.js'
import { shownTime, wallOf } from '@client/server/moments.js'
import { and } from '@client/shared/domain.js'
import { t } from '@client/shared/texts.js'
import NumberTile from './NumberTile.vue'
import RecordsTile from './RecordsTile.vue'
import SumTile from './SumTile.vue'
import TableTile from './TableTile.vue'
import { askedFor, followedFields, isCounted, knownFields } from './chosen.js'
import { useNumbers } from './numbers.js'
import { WHY_LOST, addressOf, askedBy, fewAtOnce, questionOf, readTile } from './reading.js'
import { numberRead } from './sums.js'
import { pivotOf } from './table.js'

const SLOW = 1000 // milliseconds: a question that takes longer is not asked again and again
const LIT = 1200 // milliseconds a tile stands out in after its numbers changed

export default {
  name: 'DashboardTile',
  components: { NumberTile, RecordsTile, SumTile, TableTile, ChartTile: defineAsyncComponent(() => import('./ChartTile.vue')) }, // with the drawing library, fetched for the first chart
  // picked, aside, partly, narrowed: what a reader chose, as far as it is about this tile (partFor in chosen.js, partOfSum in sums.js)
  props: { tile: Object, today: Number, menus: Array, go: { type: Function, default: null }, isLost: Boolean, picked: { type: Array, default: () => [] }, aside: { type: Array, default: () => [] }, partly: { type: Array, default: () => [] }, narrowed: Boolean },

  setup(props, { expose }) {
    expose({})
    const place = ref(null)
    // asOf: when it was read, of one that is not followed, and readAt, that in milliseconds; isAsked: whether it is being asked for; by: what was asked for `said`,
    // { fields, today, picked, narrowed }, which may be another choice than the one there is while that is on its way
    const now = reactive({ said: null, by: null, failed: false, asOf: '', readAt: 0, lit: false, isAsked: false })
    let isInSight = false
    let latest = null // only the latest reading counts: { slowest: milliseconds its slowest question took }
    let putOut = 0
    const live = useLive()
    const numbers = useNumbers()
    // Asks for a reading. One that was overtaken while its question waited for its turn does not ask any more: it would be followed as well.
    const askFor = (reading) => (action, body) =>
      fewAtOnce(async () => {
        if (reading !== latest) {
          throw new Error('overtaken')
        }
        const began = performance.now()
        const answer = await live.ask(props.tile.model, action, body, true)
        reading.slowest = Math.max(reading.slowest, performance.now() - began)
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
      const mine = { slowest: 0 }
      latest = mine
      now.isAsked = true
      live.begin()
      try {
        const fields = await knownFields(props.tile.model, followedFields(props.tile))
        const { tile, today, picked, narrowed } = props
        const said = await readTile(askFor(mine), tile, fields, today, picked)
        if (mine !== latest) {
          return
        }
        Object.assign(now, { said, by: markRaw({ fields, today, picked, narrowed }), failed: false, asOf: '' })
        if (mine.slowest > SLOW) {
          live.begin() // forgets the questions, so that nobody asks them again
          const readAt = Date.now()
          const { hour, minute } = wallOf(readAt)
          Object.assign(now, { asOf: shownTime(hour, minute), readAt })
        }
        if (isNews) {
          light()
        }
      } catch {
        if (mine === latest) {
          now.failed = true
        }
      } finally {
        if (mine === latest) {
          now.isAsked = false
        }
      }
    }
    const isSum = props.tile.type === 'sum'
    const again = () => {
      now.failed = false
      return isSum ? numbers.get(props.tile.id).asks.forEach((ask) => ask()) : read()
    }
    const isIdle = () => isCounted(props.tile) && !latest
    // Comes into sight. A sum asks nothing itself: what it is made of does, wherever that stands.
    const begin = () => {
      isInSight = true
      if (isSum) {
        numbers.need(props.tile.id)
      } else if (isIdle()) {
        read()
      }
    }

    let watching = null
    onMounted(() => {
      if (props.tile.type === 'words') {
        return
      }
      if (typeof window.IntersectionObserver !== 'function') {
        begin()
        return
      }
      watching = new window.IntersectionObserver((places) => {
        isInSight = places.at(-1).isIntersecting
        if (isInSight) {
          begin()
        }
      })
      watching.observe(place.value)
    })
    const isNeeded = () => numbers.isNeeded(props.tile.id)
    // Nobody followed what was read before it went out of sight: with a new number beside it a sum would be of two different times.
    watch(isNeeded, (isSo) => isSo && isCounted(props.tile) && (isIdle() || !isInSight) && read(), { immediate: true })
    // Compared by what they say: each change of a draft makes every tile of it anew, and only one that asks something else is to ask, as
    // is only one that follows what a reader chooses. Nobody waits for the answers to what was asked before.
    watch([() => askedBy(props.tile), () => props.today, () => askedFor(props.picked)], () => {
      if (latest) {
        live.overtake()
        read()
      }
    })
    onBeforeUnmount(() => {
      latest = null
      numbers.put(props.tile.id, null)
      live.overtake()
      clearTimeout(putOut)
      if (watching) {
        watching.disconnect()
      }
    })

    // The records behind the tile, or behind a part of it: in the menu, where this person has an entry for them.
    // Asked as the tile asked, so that they are the ones it counted. `whole`: as the ERP's own table, of what this one stands for.
    const trailOf = (words) => [words || props.tile.title || t('Dashboard'), ...(now.by.picked || []).map((one) => one.words)].join(', ')
    const addressFor = ({ within = [], words = '', record = '', whole = false } = {}) => (props.go && now.said ? addressOf(props.menus, props.tile, record ? [] : and(questionOf(props.tile, now.by.fields, now.by.today, now.by.picked).domain, within), trailOf(words), record, whole ? pivotOf(now.said) : {}) : '')
    const canOpen = computed(() => Boolean(addressFor()))
    const open = (what) => canOpen.value && props.go(addressFor(what))
    const quoted = (names) => names.map((name) => `"${name}"`).join(', ')
    const notFollowing = computed(() => [props.aside?.length && t('Does not follow {0}', quoted(props.aside)), props.partly?.length && t('A part of it does not follow {0}', quoted(props.partly))].filter(Boolean).join('. '))
    // Whether a part is looked at: chosen now, or by the number that is still there. Not where that was the same question under another start.
    // Of a sum, by any of the numbers it was worked out of.
    const isPart = computed(() => (isSum ? Boolean(now.by?.narrowed) : Boolean(props.narrowed || (now.by?.narrowed && askedFor(now.by.picked) !== askedFor(props.picked)))))

    // ---- numbers that are worked out of others (numbers.js) ----

    // What it read is put where a sum finds it, but not while it asks once more: no sum is made of an old number and a new one.
    const putOf = () => {
      const { isAsked, failed, said, asOf, readAt } = now
      return { state: isAsked || !(said || failed) ? 'asked' : failed ? 'failed' : 'read', asks: [again], asOf, readAt, narrowed: isPart.value, value: said?.value, ways: said && numberRead(props.tile, said.measure) }
    }
    if (props.tile.type === 'number') {
      watch(putOf, (said) => numbers.put(props.tile.id, said), { immediate: true })
    }
    // A sum shows what it came to until all it is made of is there again.
    // review: that a sum is never shown out of numbers of two different questions
    if (isSum) {
      watch(() => numbers.get(props.tile.id), (sum) => {
        if (sum?.state === 'read') {
          Object.assign(now, { said: sum, by: markRaw({ narrowed: sum.narrowed }), failed: false, asOf: sum.asOf })
        } else if (sum) {
          now.failed = sum.state === 'failed'
        }
      }, { immediate: true })
    }
    live.follow(read, { atOnce: true, skip: () => !isInSight && !isNeeded() })
    return { place, now, live: live.state, again, canOpen, open, notFollowing, isPart, WHY_LOST, t }
  },
}
</script>

<template>
  <section ref="place" class="ds-tile" :class="[tile.type === 'sum' ? 'number' : tile.type, tile.tone, {lit: now.lit, asked: tile.type !== 'words' && !now.said && !now.failed}]">
    <header v-if="tile.title || now.asOf || notFollowing" class="ds-title"><h2>{{ tile.title }}</h2><small v-if="notFollowing" class="ds-aside" :title="notFollowing">{{ notFollowing }}</small><button v-if="now.asOf" type="button" class="ds-as-of" :title="t('Count again')" @click="again">{{ t('As of {0}', now.asOf) }}</button></header>
    <p v-if="tile.type === 'words'" class="ds-words">{{ tile.text }}</p>
    <div v-else-if="isLost" class="ds-nothing"><b>{{ t('This tile cannot be shown to you') }}</b><span>{{ WHY_LOST }}</span></div>
    <div v-else-if="now.failed" class="ds-nothing" role="alert"><span>{{ t('Could not be read.') }}</span><button v-if="go" type="button" class="btn" @click="again">{{ t('Try again') }}</button></div>
    <div v-else-if="!now.said" class="ds-asked" aria-hidden="true" />
    <NumberTile v-else-if="tile.type === 'number'" :tile="tile" :said="now.said" :narrowed="isPart" :can-open="canOpen" @open="open" />
    <SumTile v-else-if="tile.type === 'sum'" :tile="tile" :said="now.said" :narrowed="isPart" />
    <ChartTile v-else-if="tile.type === 'chart'" :tile="tile" :said="now.said" :can-open="canOpen" @open="open" />
    <TableTile v-else-if="tile.type === 'table'" :tile="tile" :said="now.said" :menus="menus" :can-open="canOpen" @open="open" />
    <RecordsTile v-else :tile="tile" :said="now.said" :lit="live.lit" :can-open="canOpen" @open="open" />
  </section>
</template>
