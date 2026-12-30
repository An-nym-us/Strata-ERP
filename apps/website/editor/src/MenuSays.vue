<script>
// Offers to change the menu too, once a page has another name than its entry there says (PageRow.vue, PageSettings.vue). That is a
// change of the draft, which visitors see after publishing. Nothing is drawn where the menu does not say the former name.
import { computed } from 'vue'
import { t, useSide } from 'studio-kit'

export default {
  name: 'MenuSays',
  // `former`: what the page was called, empty as long as it was not renamed.
  props: { page: Object, former: { type: String, default: '' } },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const isBehind = computed(() => site.isInMenuAs(props.page, props.former))
    return { site, isBehind, t }
  },
}
</script>

<template>
  <div v-if="isBehind" class="ws-buttons ws-menu-says" role="status"><span class="st-hint">{{ t('The menu still says "{0}".', former) }}</span>
    <button type="button" class="st-button" @click="site.renameInMenu(page, former)">{{ t('Change it there too') }}</button></div>
</template>
