<script>
// The print button over a record: prints its one document at once; where there are several it opens their list, each on
// every printer the person may use as well. Not there for a record without documents.
import { computed } from 'vue'

import GearMenu from '../search/GearMenu.vue'
import { t } from '../shared/texts.js'
import { print, printing } from './printing.js'

export default {
  name: 'PrintButton',
  components: { GearMenu },
  props: { model: String, id: Number, documents: Array, printers: Array, disabled: Boolean },

  setup(props, { expose }) {
    expose({})
    const several = computed(() => {
      const all = printing(props.model, props.documents, [props.id], props.printers)
      return [{ ...all, items: all.items.map((item) => ({ ...item, disabled: props.disabled })) }]
    })
    const printOnly = () => print(props.model, [props.id], props.documents[0].id)
    const picture = 'M4.500 6V2h7v4M4.500 11.500h-2V6.500h11v5h-2M4.500 9.500h7V14h-7z'
    return { picture, printOnly, several, t }
  },
}
</script>

<template>
  <button v-if="documents.length === 1" class="btn icon print-record" type="button" :disabled="disabled" :title="t('Print')" :aria-label="t('Print')" @click="printOnly"><svg viewBox="0 0 16 16" aria-hidden="true"><path :d="picture" /></svg></button>
  <GearMenu v-else-if="documents.length" class="print-record" :parts="several" :label="t('Print')"><svg viewBox="0 0 16 16" aria-hidden="true"><path :d="picture" /></svg></GearMenu>
</template>
