<script>
// The Print Station: left open in a browser on the machine that prints, logged in with the account a printer names as its
// machine. Every few seconds it asks the server for what was sent to its printers and prints one document after the other in
// the browser (silently where the browser was started with --kiosk-printing): station.js. The server decides who receives what.
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'

import { t } from '../shared/texts.js'
import { findPrinters, newStationName, printNext } from './station.js'

// How often the station asks; the senders see a printer as on while it asked in the last minute.
const askEvery = 3000

export default {
  name: 'PrintStation',
  setup() {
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

    // Prints until nothing waits. That a document did not print stays to be read until one has.
    async function ask() {
      if (stopped || busy.value) {
        return
      }
      busy.value = true
      try {
        if (!known) {
          printers.value = await findPrinters()
          known = printers.value.length > 0
        }
        const ids = printers.value.map((one) => one.id)
        for (let job = await printNext(station, ids, { unheard }); job; job = stopped ? null : await printNext(station, ids, { unheard })) {
          printed.value = [{ id: job.id, name: job.name, at: new Date() }, ...printed.value].slice(0, 20)
          unprinted = false
          problem.value = ''
        }
        if (!unprinted) {
          problem.value = ''
        }
      } catch (error) {
        problem.value = error.message || String(error)
        unprinted = Boolean(error.unprinted)
        known = known && !error.refused
      } finally {
        busy.value = false
        if (!stopped) {
          timer = setTimeout(ask, askEvery)
        }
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
    <section class="station-card" :class="{ problem: problem, busy }" aria-live="polite">
      <span class="station-pulse" aria-hidden="true"><span></span></span>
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

<style>
.print-station { padding: 0 16px 24px; }
.station-card { display: flex; gap: 18px; align-items: center; max-width: 640px; margin: 12px auto; padding: 22px; border: 1px solid var(--line); border-radius: var(--radius); background: var(--sheet); }
.station-words { display: grid; gap: 4px; }
.station-problem { color: var(--danger); }
.station-pulse { position: relative; width: 22px; height: 22px; flex: none; }
.station-pulse span, .station-pulse::after { position: absolute; inset: 0; border-radius: 50%; background: var(--accent); content: ''; }
.station-pulse::after { animation: station-ring 2.4s ease-out infinite; }
.station-card.busy .station-pulse::after { animation-duration: 0.8s; }
.station-card.problem .station-pulse span, .station-card.problem .station-pulse::after { background: var(--danger); }
@keyframes station-ring { from { transform: scale(1); opacity: 0.6; } to { transform: scale(2.6); opacity: 0; } }
@media (prefers-reduced-motion: reduce) { .station-pulse::after { animation: none; } }
.station-printed { max-width: 640px; margin: 0 auto; padding: 0; list-style: none; display: grid; gap: 6px; }
.station-printed li { display: flex; gap: 10px; align-items: center; padding: 8px 12px; border-radius: 8px; background: var(--sheet); }
.station-printed .muted { margin-left: auto; }
.station-tick { color: var(--accent); }
.print-frame { position: fixed; right: 0; bottom: 0; width: 0; height: 0; border: 0; }
</style>
