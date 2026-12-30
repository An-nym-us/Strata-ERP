<script>
// A dashboard as those it is for see it: its name, what they can choose for all of it, and the tiles the server says are there for this
// person. What is chosen stands in the address and nowhere else: so the browser's Back takes it back, and a sent address opens it.
import { onBeforeUnmount, onMounted, reactive, ref, shallowRef } from 'vue'

import { state } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { ask } from '../kit/ask.js'
import DashboardFilters from './DashboardFilters.vue'
import DashboardGrid from './DashboardGrid.vue'
import { chosenFrom, completed, queryOf } from './chosen.js'
import { todayFace } from './periods.js'

const LOOK_AGAIN = 30000 // milliseconds until the clock is looked at again: "today" is another day after midnight

export default {
  name: 'DashboardPage',
  components: { DashboardFilters, DashboardGrid },
  props: { dashboard: Number },

  setup(props, { expose }) {
    expose({})
    const page = reactive({ said: null, problem: '' })
    const today = ref(todayFace())
    const filters = shallowRef([])
    const chosen = shallowRef({})
    const [ownPath] = location.hash.split('?')
    const queryNow = () => location.hash.split('?').slice(1).join('?')
    // Not on the way to another page, whose address says nothing of this one.
    const readAddress = () => {
      if (location.hash.split('?')[0] === ownPath) {
        chosen.value = chosenFrom(queryNow(), filters.value)
      }
    }
    const setAddress = (next) => {
      const query = queryOf(queryNow(), next, filters.value)
      location.hash = ownPath + (query && `?${query}`)
    }
    const choose = ({ id, value }) => setAddress({ ...chosen.value, [id]: value })
    const clear = () => setAddress(chosenFrom('', filters.value))
    const read = async () => {
      page.problem = ''
      try {
        const said = await ask('/api/studio/dashboard', { dashboard: props.dashboard })
        filters.value = await completed(said.filters || [], said.items)
        readAddress()
        page.said = said
      } catch (failure) {
        page.problem = failure.message
      }
    }
    const go = (address) => (location.hash = address)
    let clock = 0
    onMounted(() => {
      clock = setInterval(() => (today.value = todayFace()), LOOK_AGAIN)
      window.addEventListener('hashchange', readAddress)
      return read()
    })
    onBeforeUnmount(() => {
      clearInterval(clock)
      window.removeEventListener('hashchange', readAddress)
    })
    return { page, today, filters, chosen, choose, clear, read, go, state, t }
  },
}
</script>

<template>
  <div class="ds-page">
    <div v-if="page.problem" class="ds-nothing" role="alert"><b>{{ page.problem }}</b><button type="button" class="btn" @click="read">{{ t('Try again') }}</button></div>
    <div v-else-if="!page.said" class="ds-nothing" aria-live="polite">{{ t('Cooking...') }}</div>
    <template v-else>
      <h1 class="ds-name">{{ page.said.name }}</h1>
      <DashboardFilters v-if="filters.length" :filters="filters" :chosen="chosen" :items="page.said.items" :today="today" @choose="choose" @clear="clear" />
      <DashboardGrid v-if="page.said.items.length" :items="page.said.items" :today="today" :menus="state.menus" :go="go" :filters="filters" :chosen="chosen" />
      <div v-else class="ds-nothing"><b>{{ t('There is nothing here for you yet') }}</b></div>
    </template>
  </div>
</template>
