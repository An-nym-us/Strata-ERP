<script>
// The panel for an app made here: its name, its picture, who sees it, and taking it out of the menu or away.
import { ref } from 'vue'
import { attempt, sure } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'

import { oneAtATime } from '@client/shared/one-at-a-time.js'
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
    const side = useSide()
    const busy = ref(false)
    const putBack = oneAtATime(() => attempt(() => side.putBack()), busy)
    const takeDown = oneAtATime(async () => {
      if (await sure(t('Take it out of the menu? Nobody finds it on the home screen then. Everything about it is kept, and you can put it back.'), t('Take it out'))) {
        await attempt(side.takeDown)
      }
    }, busy)
    return { side, isLeaving: ref(false), busy, putBack, takeDown, t }
  },
}
</script>

<template>
  <div v-if="side.state === 'taken_down'" class="st-warning"><p>{{ t('It was taken out of the menu, so nobody finds it there.') }}</p><button type="button" class="st-button" :disabled="busy" @click="putBack">{{ t('Put it back in the menu') }}</button></div>
  <PanelText :label="t('Name')" :model-value="side.about.name" :most="60" @update:model-value="side.sayAbout({name: $event}, 'name')" />
  <PanelPart :title="t('Picture')"><PictureChoice :model-value="side.about.picture" :name="side.about.name" @update:model-value="side.sayAbout({picture: $event})" /></PanelPart>
  <PanelPart :title="t('Who sees it')">
    <PanelRoles :model-value="side.about.roles" :roles="side.roles" :hint="t('Everybody who may see something in it. If you add roles, only those of them who have one of the roles see the app.')" @update:model-value="side.sayAbout({roles: $event})" />
  </PanelPart>
  <footer class="st-acts"><button v-if="side.state === 'shown'" type="button" class="st-button" :disabled="busy" @click="takeDown"><StudioIcon name="eye" /><b>{{ t('Take it out of the menu') }}</b></button><button type="button" class="st-button" @click="isLeaving = true"><StudioIcon name="trash" /><b>{{ t('Take this app away...') }}</b></button></footer>
  <TakeAway v-if="isLeaving" @close="isLeaving = false" />
</template>
