<script>
// Choosing the dashboard to work on: a new one, or one there is.
import { onMounted, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import CopyDashboard from './CopyDashboard.vue'

export default {
  name: 'DashboardPicker',
  directives: { focus },
  components: { CopyDashboard, DialogBox, StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const isReady = ref(false)
    const isNaming = ref(false)
    const busy = ref(false)
    const name = ref('')
    const copied = ref(null) // the one a copy is made of
    onMounted(async () => {
      await attempt(side.learn)
      isReady.value = true
    })
    const make = oneAtATime(async () => {
      if (name.value.trim()) {
        await attempt(async () => emit('chosen', await side.make(name.value.trim())))
      }
    }, busy)
    const STATES = { draft: t('Only you see it'), shown: '', taken_down: t('Taken down') }
    return { side, isReady, isNaming, busy, name, copied, make, STATES, t }
  },
}
</script>

<template>
  <p v-if="!isReady" class="st-hint">{{ t('Cooking...') }}</p>
  <div v-else class="st-picker">
    <button type="button" class="st-new-app" @click="isNaming = true"><span><StudioIcon name="plus" :size="24" /></span><b>{{ t('New dashboard') }}</b><small>{{ t('Numbers, charts and lists on one page.') }}</small></button>
    <section v-if="side.all.length">
      <h3>{{ t('Made here') }}</h3>
      <div v-for="one in side.all" :key="one.id" class="ds-pick"><button type="button" class="st-choice" @click="$emit('chosen', String(one.id))"><StudioIcon name="bars" />{{ one.name.trim() || t('Dashboard without a name') }}<small v-if="STATES[one.state]" class="st-hint">{{ STATES[one.state] }}</small></button><button type="button" class="st-button" :title="t('Copy the dashboard')" :aria-label="t('Copy {0}', one.name.trim() || t('Dashboard without a name'))" @click="copied = one"><StudioIcon name="copy" :size="15" /><span>{{ t('Copy') }}</span></button></div>
    </section>
    <CopyDashboard v-if="copied" :dashboard="copied.id" :called="copied.name" @close="copied = null" @copied="$emit('chosen', $event)" />
    <DialogBox v-if="isNaming" :title="t('New dashboard')" @close="isNaming = false">
      <label class="st-row"><span class="st-label">{{ t('What is it called?') }}</span><input v-model="name" v-focus type="text" maxlength="60" :placeholder="t('Sales at a glance')" @keydown.enter="make"></label>
      <template #foot>
        <button type="button" class="btn" @click="isNaming = false">{{ t('Cancel') }}</button>
        <button type="button" class="btn primary" :disabled="busy || !name.trim()" @click="make">{{ t('Make it') }}</button>
      </template>
    </DialogBox>
  </div>
</template>
