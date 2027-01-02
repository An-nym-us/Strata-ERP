<script>
// The screens a menu has, and after a thin line what can be printed there; "+" makes another document.
import { ref } from 'vue'
import { t } from '@client/shared/texts.js'

import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import NewDocument from './NewDocument.vue'

export default {
  name: 'ScreenKinds',
  components: { NewDocument, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const side = useSide()
    const isMaking = ref(false)
    const at = (key) => location.hash.replace(/[^/]*$/u, key)
    const paperAt = (one) => `${side.address.split('.')[0]}.paper.${one.view}`
    return { side, isMaking, at, paperAt, t }
  },
}
</script>

<template>
  <nav v-if="side.kinds.length > 1 || side.documents.list" class="st-kinds">
    <a v-for="one in side.kinds" :key="one.key" :href="at(one.key)" :class="{on: one.key === side.address}">{{ one.label }}</a>
    <template v-if="side.documents.list">
      <i />
      <a v-for="one in side.documents.list" :key="one.view" :href="at(paperAt(one))" :class="{on: paperAt(one) === side.address}" :title="t('What is printed')"><StudioIcon name="words" :size="13" />{{ one.name }}<small v-if="!one.offered">{{ one.published ? t('Not in the Print menu') : t('Not published yet') }}</small></a>
      <button type="button" :title="t('A new document to print')" :aria-label="t('A new document to print')" @click="isMaking = true"><StudioIcon name="plus" :size="14" /></button>
    </template>
  </nav>
  <NewDocument v-if="isMaking" @close="isMaking = false" />
</template>
