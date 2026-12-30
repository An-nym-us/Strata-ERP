<script>
// What few people need of a panel, folded away under "More", with the names of what is in use there (`used`). Who opens it has
// it open for whatever is picked next.
import { computed } from 'vue'
import { PanelPart, t, useSide } from 'studio-kit'

export default {
  name: 'MorePart',
  components: { PanelPart },
  props: { used: Array },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const note = computed(() => (props.used.length ? t('In use: {0}', props.used.join(', ')) : ''))
    return { site, note, t }
  },
}
</script>

<template>
  <PanelPart :title="t('More')" :note="note" :folded="!site.showsMore" @update:folded="site.showsMore = !$event"><slot /></PanelPart>
</template>
