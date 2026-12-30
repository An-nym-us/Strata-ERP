<script>
// One thing the panel asks about a piece, a line of its list, or the header, by its description (blocks.js). It says `set`
// with what changes and, for what is typed letter by letter, a name for it.
import { PanelNumber, PanelPick, PanelSwitch, PanelText, t } from 'studio-kit'

import IconChoice from './IconChoice.vue'
import LineList from './LineList.vue'
import LinkPicker from './LinkPicker.vue'
import PictureChoice from './PictureChoice.vue'
import TableCells from './TableCells.vue'
import { filmAddress, readFilm } from './films.js'

export default {
  name: 'PieceField',
  components: { IconChoice, LineList, LinkPicker, PanelNumber, PanelPick, PanelSwitch, PanelText, PictureChoice, TableCells },
  props: { field: Object, of: Object, everywhere: Boolean },
  emits: ['set'],

  setup(props, { emit, expose }) {
    expose({})
    const set = (value) => emit('set', { more: { [props.field.key]: value } })
    const type = (value) => emit('set', { more: { [props.field.key]: value }, key: props.field.key })
    const setMoment = (value) => set(value.replace('T', ' ').slice(0, 16))
    const setFilm = (address) => readFilm(address) && emit('set', { more: readFilm(address) })
    return { set, type, setMoment, setFilm, filmAddress, t }
  },
}
</script>

<template>
  <PanelText v-if="field.kind === 'text' || field.kind === 'long'" :label="field.label" :long="field.kind === 'long'" :placeholder="field.placeholder" :hint="field.hint" :model-value="of[field.key] || ''" @update:model-value="type" />
  <LinkPicker v-else-if="field.kind === 'link'" :everywhere="everywhere" :label="field.label" :none="field.none" :model-value="of[field.key] || ''" @update:model-value="type" />
  <PanelPick v-else-if="field.kind === 'pick'" :label="field.label" :listed="field.listed || field.choices.length > 4" :choices="field.choices" :model-value="of[field.key] || field.usual" @update:model-value="set" />
  <PanelSwitch v-else-if="field.kind === 'flag'" :label="field.label" :hint="field.hint" :model-value="Boolean(of[field.key])" @update:model-value="set" />
  <PanelNumber v-else-if="field.kind === 'number'" :label="field.label" :most="field.most" :model-value="of[field.key] || 0" @update:model-value="type" />
  <PictureChoice v-else-if="field.kind === 'picture'" :label="field.label" :none="field.none" :model-value="of[field.key] || ''" @update:model-value="set" />
  <IconChoice v-else-if="field.kind === 'icon'" :label="field.label" :model-value="of[field.key] || ''" @update:model-value="set" />
  <label v-else-if="field.kind === 'moment'" class="st-row"><span class="st-label">{{ field.label }}</span><input type="datetime-local" :value="(of[field.key] || '').replace(' ', 'T')" @change="setMoment($event.target.value)"></label>
  <PanelText v-else-if="field.kind === 'film'" :label="field.label" placeholder="https://www.youtube.com/watch?v=..." :hint="of.film ? '' : t('Copy it from the page of the film.')" :model-value="filmAddress(of)" @update:model-value="setFilm" />
  <LineList v-else-if="field.kind === 'list'" v-slot="{line, set: setLine}" :field="field" :model-value="of[field.key] || []" @edit="({lines, key}) => $emit('set', {more: {[field.key]: lines}, key})"><piece-field v-for="one in field.line.filter((ask) => !ask.when || ask.when(line))" :key="one.key" :field="one" :of="line" :everywhere="everywhere" @set="({more, key}) => setLine(more, key)" /></LineList>
  <TableCells v-else-if="field.kind === 'table'" :label="field.label" :model-value="of[field.key] || []" @edit="({lines, key}) => $emit('set', {more: {[field.key]: lines}, key})" />
</template>
