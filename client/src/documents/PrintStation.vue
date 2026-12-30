<script>
// The Print Station: left open in a browser on the machine that prints, logged in with the account a printer names as its
// machine. Every few seconds it asks the server for what was sent to its printers and prints one document after the other in
// the browser (silently where the browser was started with --kiosk-printing): station.js. The server decides who receives what.
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'

import { untilGiven } from '../shared/in-turn.js'
import { oneAtATime } from '../shared/one-at-a-time.js'
import { t } from '../shared/texts.js'
import { findPrinters, newStationName, printNext } from './station.js'

// How often the station asks; the senders see a printer as on while it asked in the last minute.
const askEvery = 3000

export default {
  name: 'PrintStation',

  setup(_props, { expose }) {
    expose({})
    const printers = ref(null)
    const printed = ref([])
    const problem = ref('')
    const busy = ref(false)
    const station = newStationName()
    let timer = 0
    let stopped = false
    let known = false // whether the printers are; read again when the server refuses them, and while there are none
    let unprinted = false // what is said to be wrong is of a document, not of asking the server

    const names = computed(() => (printers.value || []).map((one) => one.name).join(', '))

    const unheard = (name, why) => {
      problem.value = t('{0} was printed, but the server could not be told so. It is told again: {1}', name, why)
    }

    const know = (found) => {
      printers.value = found
      known = found.length > 0
    }
    // Prints the next document that waits; whether that was all.
    const printOne = async () => {
      const job = stopped ? null : await printNext(station, printers.value.map((one) => one.id), { unheard })
      if (job) {
        printed.value = [{ id: job.id, name: job.name, at: new Date() }, ...printed.value].slice(0, 20)
        unprinted = false
        problem.value = ''
      }
      return !job
    }
    // Prints until nothing waits. That a document did not print stays to be read until one has.
    const printAll = oneAtATime(async () => {
      try {
        if (!known) {
          know(await findPrinters())
        }
        await untilGiven(printOne)
        if (!unprinted) {
          problem.value = ''
        }
      } catch (error) {
        problem.value = error.message || String(error)
        unprinted = Boolean(error.unprinted)
        known &&= !error.refused
      }
    }, busy)
    async function ask() {
      await printAll()
      if (!stopped) {
        timer = setTimeout(ask, askEvery)
      }
    }

    onMounted(ask)
    onBeforeUnmount(() => {
      stopped = true
      clearTimeout(timer)
    })

    const timeOf = (at) => at.toLocaleTimeString()
    return { printers, printed, problem, busy, names, timeOf, t }
  },
}
</script>

<template>
  <div class="print-station">
    <div class="cp"><div class="cp-left"><h1 class="title">{{ t('Print Station') }}</h1></div></div>
    <div v-if="!printers" class="empty">{{ t('Cooking...') }}</div>
    <div v-else-if="!printers.length" class="empty station-none">{{ t('No printer names this account as its machine. A settings administrator names it on the printer, in Settings, Printers.') }}</div>
    <template v-else>
      <section class="station-card" :class="{problem, busy}" aria-live="polite">
        <span class="station-pulse" aria-hidden="true"><span /></span>
        <div class="station-words">
          <strong>{{ busy ? t('Printing...') : t('Waiting for documents') }}</strong>
          <span class="muted">{{ t('For {0}. Leave this page open; what is sent here prints at once.', names) }}</span>
          <span v-if="problem" class="station-problem">{{ problem }}</span>
        </div>
      </section>
      <transition-group tag="ul" name="sorted" class="station-printed">
        <li v-for="one in printed" :key="one.id"><span class="station-tick" aria-hidden="true">✓</span>{{ one.name }}<span class="muted">{{ timeOf(one.at) }}</span></li>
      </transition-group>
    </template>
  </div>
</template>
