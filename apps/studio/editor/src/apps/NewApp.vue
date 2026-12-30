<script>
// The guide to a new app, in three steps: what it is called, what is in it, who sees it. Above them stands the app as it will
// look. It is made as a draft: nobody else sees it before it is published.
import { computed, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import PanelRoles from '../kit/PanelRoles.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { finds } from '../kit/finding.js'
import { useSide } from '../kit/own-side.js'
import AppPicture from './AppPicture.vue'
import PictureChoice from './PictureChoice.vue'
import { pictureOf } from './drawings.js'

const LAST = 2

export default {
  name: 'NewApp',
  directives: { focus },
  components: { DialogBox, AppPicture, PanelRoles, PictureChoice, StudioIcon },
  emits: ['close', 'made'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const step = ref(0)
    const name = ref('')
    const picture = ref('app-box')
    const chosen = ref([]) // the screens in it, in the order they were ticked
    const roles = ref([])
    const find = ref('')
    const busy = ref(false)
    const icon = computed(() => pictureOf(picture.value))
    const listed = computed(() => side.offers.filter((offer) => finds(find.value, offer.name)))
    const isIn = (offer) => chosen.value.some((one) => one.action === offer.action)
    const tick = (offer) => (chosen.value = isIn(offer) ? chosen.value.filter((one) => one.action !== offer.action) : [...chosen.value, offer])
    const make = oneAtATime(async () => {
      const about = { name: name.value.trim(), picture: picture.value, roles: roles.value }
      emit('made', await side.make(about, chosen.value))
    }, busy)
    const mayGoOn = computed(() => Boolean(name.value.trim()) && !busy.value)
    const goOn = () => {
      if (mayGoOn.value && step.value < LAST) {
        step.value += 1
        return null
      }
      return mayGoOn.value ? attempt(make) : null
    }
    const STEPS = [t('What is it called?'), t('What is in it?'), t('Who sees it?')]
    return { side, step, name, picture, chosen, roles, find, busy, icon, listed, isIn, tick, mayGoOn, goOn, STEPS, LAST, t }
  },
}
</script>

<template>
  <DialogBox :title="STEPS[step]" wide :busy="busy" @close="$emit('close')">
    <ol class="st-steps"><li v-for="(words, nth) in STEPS" :key="words" :class="{on: nth === step, done: nth < step}" :aria-current="nth === step ? 'step' : null"><i><StudioIcon v-if="nth < step" name="tick" :size="12" /><template v-else>{{ nth + 1 }}</template></i><span>{{ words }}</span></li></ol>
    <div class="st-app-look" aria-hidden="true"><AppPicture :key="picture" :icon="icon" :name="name" />
      <div><b>{{ name.trim() || t('Your app') }}</b><transition-group name="st-in" tag="span"><span v-for="offer in chosen" :key="offer.action">{{ offer.label }}</span></transition-group></div></div>
    <div :key="step" class="st-page">
      <template v-if="step === 0">
        <label class="st-row"><span class="st-label">{{ t('Name') }}</span><input v-model="name" v-focus type="text" maxlength="60" :placeholder="t('For example: Rentals')" @keydown.enter="goOn"></label>
        <PictureChoice v-model="picture" :name="name" />
      </template>
      <template v-else-if="step === 1">
        <p class="st-hint">{{ t('Tick the screens you want in it. You can add more later, and change their order.') }}</p>
        <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a screen')"></label>
        <p v-if="!listed.length" class="st-hint">{{ find ? t('No screen is called that.') : t('There is no screen to open.') }}</p>
        <div class="st-offers"><button v-for="offer in listed" :key="offer.action" type="button" class="st-choice" :class="{on: isIn(offer)}" role="checkbox" :aria-checked="isIn(offer)" @click="tick(offer)"><StudioIcon :name="isIn(offer) ? 'tick' : 'form'" />{{ offer.name }}</button></div>
      </template>
      <template v-else>
        <PanelRoles v-model="roles" :roles="side.roles" :hint="t('Everybody who may see something in it. If you add roles, only those of them who have one of the roles see the app.')" />
        <p class="st-deed">{{ t('Nobody gets a right they do not have: everybody sees only what they may see already. And nobody sees the app until you publish it.') }}</p>
      </template>
    </div>
    <template #foot>
      <button type="button" class="btn" :disabled="busy" @click="step ? step -= 1 : $emit('close')">{{ step ? t('Back') : t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!mayGoOn" @click="goOn">{{ step === LAST ? t('Make the app') : t('Next') }}</button>
    </template>
  </DialogBox>
</template>
