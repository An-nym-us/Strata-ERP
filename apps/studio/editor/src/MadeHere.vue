<script>
// Everything that was made in Studio, kind by kind, to find and to open; and after all of it was taken back, what that was, to bring
// one thing or another back.
import { computed, onMounted, ref } from 'vue'

import { formatValue } from '@client/shared/format.js'
import { attempt, start } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import TakeAllBack from './TakeAllBack.vue'
import StudioIcon from './kit/StudioIcon.vue'
import { useSide } from './kit/own-side.js'
import { bringBack, foundIn, readMade } from './made-here.js'

const STATES = { draft: t('Not published yet'), taken_down: t('Taken down'), off: t('Switched off') }

export default {
  name: 'MadeHere',
  components: { DialogBox, StudioIcon, TakeAllBack },
  emits: ['close', 'open'],

  // What "open" says is where a thing is, as the address has it: "screens/47.list".
  setup(_props, { expose }) {
    expose({})
    const side = useSide() // none where nothing is open yet
    const made = ref(null) // what there is
    const taken = ref(null) // what was taken back, once it was
    const brought = ref(new Set()) // the keys of those that are back since
    const typed = ref('')
    const isAsking = ref(false)
    const busy = ref(false)
    onMounted(() => attempt(async () => (made.value = await readMade())))
    const groups = computed(() => foundIn((taken.value || made.value)?.kinds || [], typed.value))
    const hasPublished = computed(() => Boolean(made.value?.kinds.some((one) => one.things.some(({ state }) => state === ''))))
    const canTake = computed(() => !taken.value && (hasPublished.value || Boolean(made.value?.before.some((one) => one.stops))))
    const noteOf = (one) => [one.author && `${one.author}, ${formatValue(one.on, { type: 'datetime' })}`, one.versions && t('Versions: {0}', one.versions)].filter(Boolean).join(' · ')
    // The menus are other ones now, and what stands open behind this window is published otherwise.
    const renew = async () => {
      await start()
      if (side?.address) {
        await side.open(side.address)
      }
    }
    const show = (told) => {
      isAsking.value = false
      taken.value = told
      typed.value = ''
      return attempt(renew)
    }
    const bring = oneAtATime((one, kind) =>
      attempt(async () => {
        await bringBack({ ...one, kind })
        brought.value = new Set([...brought.value, one.key])
        await renew()
      }), busy)
    return { made, taken, brought, typed, isAsking, busy, groups, canTake, noteOf, show, bring, STATES, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Everything made here')" wide :busy="busy" @close="$emit('close')">
    <p v-if="!made" class="st-hint">{{ t('Cooking...') }}</p>
    <p v-else-if="!made.kinds.length" class="st-hint">{{ t('Nothing was made here yet.') }}</p>
    <template v-else>
      <p v-if="taken" class="st-warning" role="status">{{ t('Everything is taken back. {0} things.', taken.count) }}</p>
      <label class="st-find"><StudioIcon name="search" /><input v-model="typed" type="search" :placeholder="t('Find...')" :aria-label="t('Find...')"></label>
      <p v-if="typed && !groups.length" class="st-hint">{{ t('Nothing found.') }}</p>
      <div class="st-made">
        <section v-for="group in groups" :key="group.kind">
          <h3>{{ group.label }} <small>{{ group.count }}</small></h3>
          <ul class="st-history">
            <li v-for="one in group.things" :key="one.key"><StudioIcon :name="group.icon" /><span><strong>{{ one.name.trim() || t('Without a name') }}</strong><small>{{ noteOf(one) }}</small></span>
              <template v-if="taken"><em v-if="brought.has(one.key)">{{ t('It is back') }}</em><button v-else type="button" class="btn" :disabled="busy" :aria-label="t('Bring back {0}', one.name)" @click="bring(one, group.kind)">{{ t('Bring back') }}</button></template>
              <template v-else><em v-if="one.state">{{ STATES[one.state] }}</em><button v-if="one.opens" type="button" class="btn" :aria-label="t('Open {0}', one.name)" @click="$emit('open', one.opens)">{{ t('Open') }}</button></template></li>
          </ul>
          <p v-if="group.more" class="st-hint">{{ t('and {0} more', group.more) }}</p>
        </section>
      </div>
    </template>
    <p v-if="made && made.others && !taken" class="st-hint">{{ t('{0} things that others have begun and not published are not listed.', made.others) }}</p>
    <template #foot>
      <button v-if="canTake" type="button" class="btn" @click="isAsking = true">{{ t('Take everything back...') }}</button>
      <button type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Close') }}</button>
    </template>
    <TakeAllBack v-if="isAsking" :made="made" @close="isAsking = false" @taken="show" />
  </DialogBox>
</template>
