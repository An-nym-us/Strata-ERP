<script>
// Something more for readers to choose: first what kind of thing it is, then which of those the tiles are about.
import { computed, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { finds } from '../kit/finding.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { KINDS_OF_FILTER } from './chosen.js'
import { offeredFor } from './filters.js'

export default {
  name: 'AddFilter',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const board = useSide()
    const kind = ref('')
    const offers = ref(null) // null while they are looked for
    const asked = ref('')
    const busy = ref(false)
    const listed = computed(() => (offers.value || []).filter((one) => finds(asked.value, one.label)))
    const add = oneAtATime(async (about) => {
      await attempt(async () => {
        await board.addFilter(kind.value, about)
        emit('close')
      })
    }, busy)
    async function choose(chosen) {
      kind.value = chosen
      offers.value = null
      asked.value = ''
      if (chosen === 'date') {
        await add(null) // there is nothing more to ask
        return
      }
      const found = await offeredFor(chosen, board.items)
      if (kind.value === chosen) {
        offers.value = found
      }
    }
    return { kind, offers, asked, busy, listed, add, choose, KINDS_OF_FILTER, t }
  },
}
</script>

<template>
  <DialogBox :title="t('What can readers choose?')" @close="$emit('close')">
    <div class="st-picker">
      <div class="st-works" role="group" :aria-label="t('What can readers choose?')"><button v-for="one in KINDS_OF_FILTER" :key="one.kind" type="button" :class="{on: one.kind === kind}" :aria-pressed="one.kind === kind" :disabled="busy" @click="choose(one.kind)">
        <StudioIcon :name="one.icon" :size="24" /><b>{{ one.label }}</b><small>{{ one.hint }}</small></button></div>
      <template v-if="kind && kind !== 'date'">
        <p v-if="!offers" class="st-hint">{{ t('Cooking...') }}</p>
        <template v-else>
          <label v-if="offers.length" class="st-find"><StudioIcon name="search" /><input v-model="asked" v-focus type="text" :placeholder="t('Find it by its name')"></label>
          <p v-if="!listed.length" class="st-hint">{{ asked ? t('Nothing is called that.') : t('No tile is about such a thing.') }}</p>
          <div class="st-offers"><button v-for="one in listed" :key="one.key" type="button" class="st-choice" :disabled="busy" @click="add(one)">{{ one.label }}</button></div>
        </template>
      </template>
    </div>
  </DialogBox>
</template>
