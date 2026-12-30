<script>
// A screen of an app's own (ir.client.screen), at #/s/<tag>: fetches its program and lets it draw into the page, until the
// person goes elsewhere.
import { onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { onBeforeRouteLeave, useRoute } from 'vue-router'

import { leaveWithChanges } from '../forms/leaving.js'
import { t } from '../shared/texts.js'
import { givenTo, ownScreen, program } from './app-screens.js'

export default {
  name: 'AppScreen',

  setup(_props, { expose }) {
    expose({})
    const route = useRoute()
    const place = ref(null)
    const problem = ref('')
    const loading = ref(true)
    let turn = 0 // each start is one of its own: one that comes too late is ended at once
    let running = null // what ends the program that is on
    const stop = () => {
      turn += 1
      const last = running
      running = null
      if (last) {
        last()
      }
    }
    const start = async (tag) => {
      stop()
      if (!tag) {
        return // the address is another screen's already
      }
      const mine = turn
      const screen = ownScreen(tag)
      problem.value = screen ? '' : t('This screen is not part of Strata: {0}', tag)
      loading.value = Boolean(screen)
      if (!screen) {
        return
      }
      const { given, end } = givenTo(screen)
      try {
        const loaded = await program.load(screen.module)
        if (mine !== turn) {
          return
        }
        const element = document.createElement('div') // a new one each time: nothing of the last is left in it
        element.className = 'own-screen'
        place.value.replaceChildren(element)
        const ended = await loaded.mount(element, given)
        const endAll = () => {
          end()
          if (typeof ended === 'function') {
            ended()
          }
        }
        if (mine === turn) {
          running = endAll
        } else {
          endAll()
        }
      } catch (failure) {
        end()
        if (mine === turn) {
          problem.value = t('{0} could not be opened: {1}', screen.name, failure.message)
        }
      } finally {
        if (mine === turn) {
          loading.value = false
        }
      }
    }
    onMounted(() => start(route.params.tag))
    watch(() => route.params.tag, start)
    onBeforeRouteLeave(() => leaveWithChanges(true))
    onBeforeUnmount(stop)
    return { place, problem, loading, t }
  },
}
</script>

<template>
  <div v-if="problem" class="empty"><p class="empty-title">{{ problem }}</p></div>
  <div v-else-if="loading" class="empty">{{ t('Cooking...') }}</div>
  <div v-show="!problem" ref="place" class="own-screen-place" />
</template>
