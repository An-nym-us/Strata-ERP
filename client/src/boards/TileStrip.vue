<script>
// The strip of numbers above a view's records (tiles.js): each counts up, and a press opens the records behind it. One whose
// action the person may not open is not there.
import { ref, watch } from 'vue'
import { useRouter } from 'vue-router'

import { and } from '../shared/domain.js'
import { useLive } from '../server/live.js'
import { staggerOf } from '../shared/motion.js'
import { questions } from '../shared/newest.js'
import { bindAction, loadAction, loadActionViews } from '../shared/store.js'
import { readTile, readTileCurrency, tileText, tilesOf } from './tiles.js'
import { routeOf } from '../shared/trail.js'
import CountUp from '../shared/CountUp.vue'

const ROUND = 2 * Math.PI * 15 // the length of the ring a share is drawn on

export default {
  name: 'TileStrip',
  components: { CountUp },
  props: { arch: Object, names: Object },

  setup(props, { expose }) {
    expose({})
    const router = useRouter()
    const tiles = ref([])
    const { ask, begin, follow } = useLive()
    const asked = questions()
    async function read(tile, isWanted) {
      const show = (seen) => isWanted() && Object.assign(tile, seen)
      try {
        const action = bindAction(await loadAction(tile.action), 0)
        const { fields } = await loadActionViews(action)
        const groups = (body) => ask(action.res_model, 'read_group', body, true)
        const [value, currency] = await Promise.all([readTile(groups, tile, action, fields), readTileCurrency(groups, tile, action, fields).catch(() => 0)])
        show({ value, currency, state: 'shown' })
      } catch {
        show({ state: 'hidden' }) // not this person's to see, or the server is away: the records below say so
      }
    }
    const open = (tile) => {
      const domain = and(tile.of || [], tile.domain)
      return router.push(routeOf({ action: tile.action, record: '', links: [], from: null }, domain.length ? { d: JSON.stringify(domain), dn: tile.label } : {}))
    }
    const textOf = (tile) => (value) => tileText(tile, value)
    const readAll = () => {
      begin()
      const isWanted = asked.begin()
      return Promise.all(tiles.value.map((tile) => read(tile, isWanted)))
    }
    follow(readAll, { atOnce: true })
    watch(
      () => [props.arch, props.names],
      ([arch, names]) => {
        tiles.value = tilesOf(arch, names).map((tile, at) => ({ ...tile, at, state: 'asked', value: 0 }))
        readAll()
      },
      { immediate: true },
    )
    return { tiles, open, textOf, staggerOf, ROUND }
  },
}
</script>

<template>
  <div v-if="tiles.some((tile) => tile.state !== 'hidden')" class="tiles">
    <template v-for="tile in tiles" :key="tile.at">
      <button v-if="tile.state !== 'hidden'" class="tile" :class="[tile.tone, {asked: tile.state === 'asked', nothing: !tile.value}]" type="button" :style="{'--i': staggerOf(tile.at, 45)}" @click="open(tile)">
        <svg v-if="tile.of" class="tile-ring" viewBox="0 0 36 36" aria-hidden="true"><circle cx="18" cy="18" r="15" /><circle class="part" cx="18" cy="18" r="15" :style="{strokeDasharray: ROUND, strokeDashoffset: ROUND * (1 - (tile.value || 0))}" /></svg>
        <span class="tile-words"><b class="tile-number"><span v-if="tile.value === null">–</span><CountUp v-else :value="tile.value" :digits="tile.of ? 2 : tile.measure === '__count' ? 0 : 1" :show="textOf(tile)" /></b><span class="tile-label">{{ tile.label }}</span></span>
      </button>
    </template>
  </div>
</template>
