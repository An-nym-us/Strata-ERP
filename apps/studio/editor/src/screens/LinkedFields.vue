<script>
// The fields of linked records in a list of fields (useLinked in linked.js): those of the one that was opened, with the way back, or those
// that fit what was typed; else a way into each of `links`.
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { pictureFor } from './fields.js'

export default {
  name: 'LinkedFields',
  components: { StudioIcon },
  props: { linked: Object, links: Array, chosen: { type: Array, default: () => [] } }, // chosen: the paths that are ticked
  emits: ['choose', 'take'],

  setup(props, { expose }) {
    expose({})
    const iconOf = (field) => (props.chosen.includes(field.name) ? 'tick' : pictureFor(field))
    return { iconOf, t }
  },
}
</script>

<template>
  <template v-if="linked.into">
    <button type="button" class="quiet st-button st-within" @click="linked.back()"><StudioIcon name="back" :size="13" />{{ t('All fields') }}</button>
    <b class="st-label">{{ linked.title }}</b>
    <p v-if="!linked.inside.length" class="st-hint">{{ t('No field is called that.') }}</p>
    <button v-for="field in linked.inside" :key="field.name" type="button" class="st-choice" :class="{on: chosen.includes(field.name)}" :title="field.help || ''" @pointerdown="$emit('take', {event: $event, field})" @click="$emit('choose', field)"><StudioIcon :name="iconOf(field)" />{{ field.label }}</button>
  </template>
  <template v-else>
    <button v-for="field in linked.found" :key="field.name" type="button" class="st-choice" :class="{on: chosen.includes(field.name)}" :title="field.help || ''" @pointerdown="$emit('take', {event: $event, field})" @click="$emit('choose', field)"><StudioIcon :name="iconOf(field)" />{{ linked.foundAs(field) }}</button>
    <button v-for="link in links" :key="link.name" type="button" class="st-choice st-into" @click="linked.open(link)">{{ t('Fields of: {0}', link.label) }}<StudioIcon name="on" /></button>
  </template>
</template>
