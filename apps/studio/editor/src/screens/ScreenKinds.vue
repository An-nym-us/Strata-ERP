<script>
// The screens a menu has, after a thin line what can be printed there, and after another what a window prints that is opened from there;
// "+" makes another document.
import { computed, ref } from 'vue'
import { t } from '@client/shared/texts.js'

import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import NewDocument from './NewDocument.vue'
import { calledSheet } from './paperlooks.js'

export default {
  name: 'ScreenKinds',
  components: { NewDocument, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const side = useSide()
    const isMaking = ref(false)
    const at = (key) => location.hash.replace(/[^/]*$/u, key)
    const paperAt = (one) => `${side.address.split('.')[0]}.paper.${one.view}`
    const isOfWindow = (one) => Boolean(one.model) && one.model !== side.action?.res_model
    const printed = computed(() => side.documents.list.filter((one) => !isOfWindow(one)))
    const fromWindows = computed(() => side.documents.list.filter(isOfWindow))
    const called = (one) => (one.labels ? t('{0}, {1}', one.name, calledSheet(one.labels)) : one.name)
    return { side, isMaking, at, paperAt, printed, fromWindows, called, t }
  },
}
</script>

<template>
  <nav v-if="side.kinds.length > 1 || side.documents.list" class="st-kinds">
    <a v-for="one in side.kinds" :key="one.key" :href="at(one.key)" :class="{on: one.key === side.address}">{{ one.label }}</a>
    <template v-if="side.documents.list">
      <i />
      <a v-for="one in printed" :key="one.view" :href="at(paperAt(one))" :class="{on: paperAt(one) === side.address}" :title="t('What is printed')"><StudioIcon name="words" :size="13" />{{ one.name }}<small v-if="!one.offered">{{ one.published ? t('Not in the Print menu') : t('Not published yet') }}</small></a>
      <button type="button" :title="t('A new document to print')" :aria-label="t('A new document to print')" @click="isMaking = true"><StudioIcon name="plus" :size="14" /></button>
      <template v-if="fromWindows.length">
        <i /><span class="st-kinds-of">{{ t('Printed from a window') }}</span>
        <a v-for="one in fromWindows" :key="one.view" :href="at(paperAt(one))" :class="{on: paperAt(one) === side.address}" :title="t('What is printed')"><StudioIcon name="words" :size="13" />{{ called(one) }}</a>
      </template>
    </template>
  </nav>
  <NewDocument v-if="isMaking" @close="isMaking = false" />
</template>
