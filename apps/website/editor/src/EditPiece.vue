<script>
// The panel for a piece: what its kind asks for (blocks.js); and under "More" the box behind it, what few people need of its kind,
// where it stands in its place, how it comes into view and how it stands on a phone. Of a piece no app brings now nothing is asked: it can be moved, or taken away, and
// what it says is kept for when the app brings it again. Why that is so stands in its place on the page, drawn by the server
// (NoteFor in Brought.cpp), and nowhere else: so nobody reads that an app is gone which only failed.
import { computed } from 'vue'
import { PanelPick, StudioIcon, t, useSide } from 'studio-kit'

import BoxChoice from './BoxChoice.vue'
import MorePart from './MorePart.vue'
import MovementChoice from './MovementChoice.vue'
import PieceField from './PieceField.vue'
import { SEEN_ON } from './choices.js'
import { coloursOn, hintOn, unlessUsual, usedOfBox } from './ground.js'
import { isInTurn } from './movement.js'

const FILLING = ['picture', 'slides', 'wall', 'compare', 'film', 'map'] // they are as high as their place
const STANDS = [['', t('As usual')], ['top', t('At the top')], ['middle', t('In the middle')], ['bottom', t('At the bottom')]]

export default {
  name: 'EditPiece',
  components: { BoxChoice, MorePart, MovementChoice, PanelPick, PieceField, StudioIcon },
  props: { item: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const kind = computed(() => site.kindOf(props.item))
    const isOrdered = computed(() => site.pickedSection().items.some((item) => item.phone))
    // The shape behind a picture stands on the background of the section.
    const onGround = (field) => {
      const { background } = site.pickedSection()
      const colour = props.item[field.key] || field.usual
      return { ...field, choices: coloursOn(background, colour), hint: hintOn(background, colour) }
    }
    // Some say something about what is chosen: their `hint` is worked out from the piece.
    const told = (field) => (typeof field.hint === 'function' ? { ...field, hint: field.hint(props.item) } : field)
    const fields = computed(() => kind.value.fields.filter((field) => !field.when || field.when(props.item)).map((field) => (field.key === 'figure_in' ? onGround(field) : told(field))))
    const inTurn = computed(() => isInTurn(site.pickedSection()))
    const usual = computed(() => fields.value.filter((field) => !field.rare))
    const rare = computed(() => fields.value.filter((field) => field.rare))
    // What of "More" this piece uses, as the panel calls it; what is asked about something else there goes without saying.
    const used = computed(() => {
      const { item } = props
      const isUsed = ({ key, usual: otherwise = '', when }) => !when && Boolean(item[key]) && item[key] !== otherwise
      return [...usedOfBox(item), ...rare.value.filter(isUsed).map((field) => field.label), ...(item.stands ? [t('Stands in its place')] : []), ...(item.appear ? [t('When it comes into view')] : []), ...(item.hide_on ? [t('Seen')] : []), ...(isOrdered.value ? [t('On a phone')] : [])]
    })
    const seenOn = (where) => site.setItem({ hide_on: where })
    const canStand = computed(() => !FILLING.includes(props.item.type))
    const standAt = (place) => site.setItem({ stands: unlessUsual(place) })
    return { canStand, standAt, STANDS, site, kind, fields, usual, rare, used, isOrdered, inTurn, seenOn, SEEN_ON, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon :name="kind.icon" :size="20" /><b>{{ kind.label }}</b></header>
  <p v-if="Array.isArray(item.text)" class="st-hint">{{ t('Click its words on the page once more to type in them.') }}</p>
  <PieceField v-for="field in usual" :key="field.key" :data-field="field.key" :field="field" :of="item" @set="({more, key}) => site.setItem(more, key)" />
  <p v-if="kind.isMissing" class="st-hint">{{ t('Nothing can be changed in this piece of the app "{0}" now. The page says why, in its place. What it holds is kept, and is there again once the app brings it.', kind.app) }}</p>
  <MorePart v-else :used="used">
    <BoxChoice :item="item" />
    <PieceField v-for="field in rare" :key="field.key" :data-field="field.key" :field="field" :of="item" @set="({more, key}) => site.setItem(more, key)" />
    <PanelPick v-if="canStand" listed :label="t('Stands in its place')" :choices="STANDS" :hint="item.stands ? t('You see it where the place is higher than the piece.') : ''" :model-value="item.stands || ''" @update:model-value="standAt" />
    <MovementChoice is-piece :of="item" :in-turn="inTurn" />
    <PanelPick listed :label="t('Seen')" :choices="SEEN_ON" :model-value="item.hide_on || ''" @update:model-value="seenOn" />
    <div class="st-row"><span class="st-label">{{ t('On a phone the pieces stand below each other.') }}</span>
      <div class="ws-buttons"><button type="button" class="st-button" @click="site.moveOnPhone(-1)"><StudioIcon name="up" />{{ t('Earlier') }}</button><button type="button" class="st-button" @click="site.moveOnPhone(1)"><StudioIcon name="down" />{{ t('Later') }}</button>
        <button v-if="isOrdered" type="button" class="st-button" @click="site.forgetPhoneOrder()">{{ t('As on the computer') }}</button></div></div>
  </MorePart>
</template>
