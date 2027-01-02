<script>
// Choosing the app to arrange: a new one, one that was made here, or one that was installed, which gets entries beside its own.
import { computed, onMounted, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import AppPicture from './AppPicture.vue'
import NewApp from './NewApp.vue'
import { pictureOf } from './drawings.js'

export default {
  name: 'AppPicker',
  components: { AppPicture, NewApp, StudioIcon },
  emits: ['chosen'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const isMaking = ref(false)
    const isReady = ref(false)
    const busy = ref(false)
    onMounted(async () => {
      await attempt(side.learn)
      isReady.value = true
    })
    const shipped = computed(() => side.shippedApps())
    const begin = (menu) => attempt(async () => emit('chosen', await side.begin(menu)))
    const putBack = oneAtATime((one) => attempt(() => side.putBack(one.id)), busy)
    return { side, isMaking, isReady, busy, shipped, begin, putBack, pictureOf, t }
  },
}
</script>

<template>
  <p v-if="!isReady" class="st-hint">{{ t('Cooking...') }}</p>
  <div v-else class="st-picker">
    <button type="button" class="st-new-app" @click="isMaking = true"><span><StudioIcon name="plus" :size="24" /></span><b>{{ t('New app') }}</b><small>{{ t('Out of screens you have already.') }}</small></button>
    <section v-if="side.owns.length">
      <h3>{{ t('Made here') }}</h3>
      <div v-for="one in side.owns" :key="one.id" class="st-own-app"><button type="button" class="st-choice" @click="$emit('chosen', String(one.id))"><AppPicture :icon="pictureOf(one.picture)" :name="one.name" />{{ one.name }}<small v-if="one.state === 'taken_down'" class="st-hint">{{ t('Taken down') }}</small></button>
        <button v-if="one.state === 'taken_down'" type="button" class="st-button" :disabled="busy" @click="putBack(one)">{{ t('Put it back in the menu') }}</button></div>
    </section>
    <section v-if="shipped.length">
      <h3>{{ t('Put entries of your own into the menu of') }}</h3>
      <button v-for="menu in shipped" :key="menu.id" type="button" class="st-choice" @click="begin(menu)"><AppPicture :icon="menu.icon || ''" :name="menu.name" />{{ menu.name }}</button>
    </section>
    <NewApp v-if="isMaking" @close="isMaking = false" @made="$emit('chosen', $event)" />
  </div>
</template>
