<script>
// The panel for an app made here: its name, its picture, who sees it, and taking it away.
import { ref } from 'vue'
import { t } from '@client/shared/texts.js'

import PanelPart from '../kit/PanelPart.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import PictureChoice from './PictureChoice.vue'
import TakeAway from './TakeAway.vue'

export default {
  name: 'AppAbout',
  components: { PanelPart, PanelRoles, PanelText, PictureChoice, StudioIcon, TakeAway },

  setup(_props, { expose }) {
    expose({})
    return { side: useSide(), isLeaving: ref(false), t }
  },
}
</script>

<template>
  <PanelText :label="t('Name')" :model-value="side.about.name" :most="60" @update:model-value="side.sayAbout({name: $event}, 'name')" />
  <PanelPart :title="t('Picture')"><PictureChoice :model-value="side.about.picture" :name="side.about.name" @update:model-value="side.sayAbout({picture: $event})" /></PanelPart>
  <PanelPart :title="t('Who sees it')">
    <PanelRoles :model-value="side.about.roles" :roles="side.roles" :hint="t('Everybody who may see something in it. If you add roles, only those of them who have one of the roles see the app.')" @update:model-value="side.sayAbout({roles: $event})" />
  </PanelPart>
  <footer class="st-acts"><button type="button" class="st-button" @click="isLeaving = true"><StudioIcon name="trash" /><b>{{ t('Take this app away...') }}</b></button></footer>
  <TakeAway v-if="isLeaving" @close="isLeaving = false" />
</template>
