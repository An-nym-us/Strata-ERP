<script>
// How the screen is written, for those who know XML: only in debug mode, only to look at. Asked for when the tab is opened and
// again after each change while it is open.
import { ref, shallowRef, watch } from 'vue'

import ViewTree from '@client/debug/ViewTree.vue'
import { titleOf } from '@client/settings/apps.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'ScreenXml',
  components: { PanelPart, ViewTree },

  setup(_props, { expose }) {
    expose({})
    const side = useSide()
    const xml = shallowRef(null) // { whole, studio, left_out, numbered }
    const problem = ref('')
    watch(
      () => side.draft.content,
      async (changes) => {
        try {
          const got = await side.writtenAs(changes)
          if (changes === side.draft.content) {
            xml.value = got
            problem.value = ''
          }
        } catch (failure) {
          problem.value = failure.message
        }
      },
      { immediate: true },
    )
    return { xml, problem, titleOf, t }
  },
}
</script>

<template>
  <p v-if="problem" class="st-warning">{{ problem }}</p>
  <p v-if="!xml && !problem" class="st-hint">{{ t('Cooking...') }}</p>
  <template v-if="xml">
    <PanelPart v-if="xml.left_out.length" :title="t('Has no place on this screen')">
      <div v-for="(one, nth) in xml.left_out" :key="nth" class="st-lost"><b>{{ one.app ? titleOf(one.app) : one.name }}</b><code>{{ one.at }}</code><small>{{ one.why }}</small></div>
    </PanelPart>
    <PanelPart :title="t('The whole screen')"><div class="st-xml"><ViewTree :arch="xml.whole" /></div></PanelPart>
    <p v-if="!xml.numbered" class="st-hint">{{ t('A new button that opens linked records is shown by its lasting name. When it is published, its name becomes the number of a window made for it.') }}</p>
    <PanelPart :title="t('What Studio changes')"><div v-if="xml.studio" class="st-xml"><ViewTree :arch="xml.studio" /></div><p v-else class="st-hint">{{ t('Nothing is changed in Studio.') }}</p></PanelPart>
  </template>
</template>
