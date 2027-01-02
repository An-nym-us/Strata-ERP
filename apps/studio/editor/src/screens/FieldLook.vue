<script>
// How the picked field looks: as stars, as a ring, as a face (looks.js), each with a small picture to choose by; and how exact a moment
// is shown; whether it is bold on a card, and of the steps of a record whether people can click them, which the app decides. Nothing is
// asked where a field has one look alone.
import { computed } from 'vue'

import { precisionOf } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { optionsOf } from '@client/views/views.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import { useSide } from '../kit/own-side.js'
import LookPicture from './LookPicture.vue'
import { isAlways, withAttribute } from './changes.js'
import { exactlyAs, exactnessFor, looksFor, standsOn } from './looks.js'
import { isOpen, shippedOf } from './naming.js'

const STEPS = 'statusbar'
// What a press on a step does, as the client reads it (StageBar.vue).
function stepsWords({ field, attrs }) {
  const isClickable = Number(optionsOf(attrs).clickable || 0) && !field.readonly && !isAlways(attrs.readonly)
  return isClickable ? t('People can click a step to go there. The app has it so.') : t('Only to look at. The buttons of the app take a record from step to step.')
}

export default {
  name: 'FieldLook',
  components: { LookPicture, PanelPart, PanelPick, PanelSwitch },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const shipped = (attribute) => shippedOf(screen, screen.picked, attribute)
    // The picked field, where it stands and what is said of it; null where there is nothing to choose.
    const thing = computed(() => {
      const node = screen.pickedNode()
      const field = node && isOpen(screen, screen.picked, 'look') ? screen.fieldOf(node) : null
      const place = field ? standsOn(screen.arch, node) : ''
      return place ? { field, place, attrs: node.attrs } : null
    })
    const now = computed(() => thing.value?.attrs.widget || '')
    const looks = computed(() => (thing.value ? looksFor(thing.value.field, thing.value.place, now.value, shipped('widget')) : []))
    const steps = computed(() => (now.value === STEPS && ['top', 'form'].includes(thing.value.place) ? stepsWords(thing.value) : ''))
    const isLocked = computed(() => thing.value && !steps.value && thing.value.place !== 'kanban' && (thing.value.place !== 'list' || Boolean(screen.arch.attrs.editable)) && looks.value.some((look) => look.seen && look.widget === now.value))
    const choose = (look) => {
      const [picked, was] = [screen.picked, shipped('widget')]
      const next = (changes) => withAttribute(changes, picked, 'widget', look.widget, was)
      return look.seen ? screen.takeAway(next, 'look') : screen.change(next)
    }
    const exactness = computed(() => (thing.value ? exactnessFor(thing.value.field, thing.value.place, thing.value.attrs, shipped('precision')) : []))
    const exactNow = computed(() => precisionOf(thing.value?.attrs))
    const setExact = (value) => {
      const [picked, was] = [screen.picked, shipped('precision')]
      const said = exactlyAs(value, thing.value.attrs, was)
      return screen.change((changes) => withAttribute(changes, picked, 'precision', said, was))
    }
    // Only what is written on a card can be bold.
    const mayBeBold = computed(() => thing.value?.place === 'kanban' && !thing.value.field.file && !['binary', 'image'].includes(thing.value.field.type))
    const isBold = computed(() => isAlways(thing.value?.attrs.bold))
    const setBold = (on) => {
      const [picked, was] = [screen.picked, shipped('bold')]
      const value = isAlways(was) === on ? was : on ? '1' : ''
      return screen.change((changes) => withAttribute(changes, picked, 'bold', value, was))
    }
    return { now, looks, steps, isLocked, choose, exactness, exactNow, setExact, mayBeBold, isBold, setBold, t }
  },
}
</script>

<template>
  <PanelPart v-if="looks.length > 1 || exactness.length || steps || mayBeBold" :title="t('How it looks')">
    <div v-if="looks.length > 1" class="st-look-cards" role="group" :aria-label="t('How it looks')">
      <button v-for="look in looks" :key="look.widget" type="button" :class="{on: look.widget === now}" :aria-pressed="look.widget === now" @click="choose(look)"><LookPicture :look="look.own ? 'own' : look.widget" /><span>{{ look.label() }}</span></button>
    </div>
    <p v-if="isLocked" class="st-hint">{{ t('Nobody can type in it here.') }}</p>
    <p v-if="steps" class="st-hint">{{ steps }}</p>
    <PanelSwitch v-if="mayBeBold" :label="t('Bold')" :model-value="isBold" @update:model-value="setBold" />
    <PanelPick v-if="exactness.length" :label="t('Day and time')" :model-value="exactNow" :choices="exactness" listed @update:model-value="setExact" />
  </PanelPart>
</template>
