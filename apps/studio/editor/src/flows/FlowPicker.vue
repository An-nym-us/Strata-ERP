<script>
// Choosing the automation to work on: a new one, or one there is.
import { computed, onMounted, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'FlowPicker',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const board = useSide()
    const isReady = ref(false)
    const isMaking = ref(false)
    const busy = ref(false)
    const name = ref('')
    const find = ref('')
    const model = ref('')
    onMounted(async () => {
      await attempt(board.learn)
      isReady.value = true
    })
    const listed = computed(() => board.kinds.filter((one) => finds(find.value, one.name)))
    const isWhole = computed(() => Boolean(name.value.trim() && model.value))
    const make = oneAtATime(async () => {
      if (isWhole.value) {
        await attempt(async () => emit('chosen', await board.make(name.value.trim(), model.value)))
      }
    }, busy)
    const stateOf = (one) => (one.published ? one.on ? t('Switched on') : t('Switched off') : t('Not published yet'))
    return { board, isReady, isMaking, busy, name, find, model, listed, isWhole, make, stateOf, t }
  },
}
</script>

<template>
  <p v-if="!isReady" class="st-hint">{{ t('Cooking...') }}</p>
  <div v-else class="st-picker">
    <button type="button" class="st-new-app" @click="isMaking = true"><span><StudioIcon name="plus" :size="24" /></span><b>{{ t('New automation') }}</b><small>{{ t('When something is made or changed, let something happen by itself.') }}</small></button>
    <section v-if="board.all.length">
      <h3>{{ t('Made here') }}</h3>
      <button v-for="one in board.all" :key="one.id" type="button" class="st-choice" @click="$emit('chosen', String(one.id))"><StudioIcon name="flow" />{{ one.name }}<small class="fl-chip" :class="{on: one.on}">{{ stateOf(one) }}</small></button>
    </section>
    <DialogBox v-if="isMaking" :title="t('New automation')" @close="isMaking = false">
      <label class="st-row"><span class="st-label">{{ t('What is it called?') }}</span><input v-model="name" v-focus type="text" maxlength="60" :placeholder="t('Large orders')"></label>
      <p class="fl-asked st-label">{{ t('What is it about?') }}</p>
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a screen')"></label>
      <p v-if="!listed.length" class="st-hint">{{ find ? t('No screen is called that.') : t('There is no screen to choose from.') }}</p>
      <div class="fl-asked st-offers"><button v-for="one in listed" :key="one.model" type="button" class="st-choice" :class="{on: one.model === model}" :aria-pressed="one.model === model" @click="model = one.model"><StudioIcon :name="one.model === model ? 'tick' : 'form'" />{{ one.name }}</button></div>
      <template #foot>
        <button type="button" class="btn" @click="isMaking = false">{{ t('Cancel') }}</button>
        <button type="button" class="btn primary" :disabled="busy || !isWhole" @click="make">{{ t('Make it') }}</button>
      </template>
    </DialogBox>
  </div>
</template>
