<script>
// One thing the panel asks about a piece, a line of its list, or the header, by its description (blocks.js). It says `set`
// with what changes and, for what is typed letter by letter, a name for it. In a list it also knows the lines and where its
// own stands (`at`), and says `lines` where more than its own changes.
import { PanelNumber, PanelPick, PanelSwitch, PanelText, notify, t } from 'studio-kit'

import FormPeople from './FormPeople.vue'
import IconChoice from './IconChoice.vue'
import LineList from './LineList.vue'
import LinkPicker from './LinkPicker.vue'
import PictureChoice from './PictureChoice.vue'
import QuestionRule from './QuestionRule.vue'
import RecordChoice from './RecordChoice.vue'
import TableCells from './TableCells.vue'
import { filmAddress, readFilm } from './films.js'
import { freedWords } from './form-rules.js'

export default {
  name: 'PieceField',
  components: { FormPeople, IconChoice, LineList, LinkPicker, PanelNumber, PanelPick, PanelSwitch, PanelText, PictureChoice, QuestionRule, RecordChoice, TableCells },
  props: { field: Object, of: Object, everywhere: Boolean, lines: { type: Array, default: () => [] }, at: { type: Number, default: 0 } },
  emits: ['set', 'lines'],

  setup(props, { emit, expose }) {
    expose({})
    // Of a field that `leaves`, what is usual is not said at all: choosing something and back again leaves the piece as it was.
    const moreOf = (value) => {
      const { key, leaves, usual } = props.field
      return { [key]: leaves && (!value || value === usual) ? undefined : value }
    }
    const set = (value) => emit('set', { more: moreOf(value) })
    const type = (value) => emit('set', { more: moreOf(value), key: props.field.key })
    // A list gives what is chosen as a text, also where the choices are numbers.
    const choose = (value) => set((props.field.choices.find(([one]) => String(one) === String(value)) || [value])[0])
    const setMoment = (value) => set(value.replace('T', ' ').slice(0, 16))
    const setFilm = (address) => readFilm(address) && emit('set', { more: readFilm(address) })
    const setLines = (lines, key) => {
      const { lines: next, freed } = props.field.follow ? props.field.follow(props.of[props.field.key] || [], lines) : { lines, freed: [] }
      emit('set', { more: { [props.field.key]: next }, key })
      if (freed.length) {
        notify(freedWords(freed))
      }
    }
    const askedOf = (line, at) => props.field.line.filter((ask) => !ask.when || ask.when(line, (props.of[props.field.key] || []).slice(0, at)))
    return { set, type, choose, setMoment, setFilm, setLines, askedOf, filmAddress, t }
  },
}
</script>

<template>
  <PanelText v-if="field.kind === 'text' || field.kind === 'long'" :label="field.label" :long="field.kind === 'long'" :placeholder="field.placeholder" :hint="field.hint" :model-value="of[field.key] || ''" @update:model-value="type" />
  <LinkPicker v-else-if="field.kind === 'link'" :everywhere="everywhere" :label="field.label" :none="field.none" :model-value="of[field.key] || ''" @update:model-value="type" />
  <PanelPick v-else-if="field.kind === 'pick'" :label="field.label" :listed="field.listed || field.choices.length > 4" :choices="field.choices" :hint="field.hint" :model-value="of[field.key] || field.usual" @update:model-value="choose" />
  <PanelSwitch v-else-if="field.kind === 'flag'" :label="field.label" :hint="field.hint" :model-value="Boolean(of[field.key])" @update:model-value="set" />
  <PanelNumber v-else-if="field.kind === 'number'" :label="field.label" :least="field.least" :most="field.most" :model-value="of[field.key] ?? field.least ?? 0" @update:model-value="type" />
  <PictureChoice v-else-if="field.kind === 'picture'" :label="field.label" :hint="field.hint" :none="field.none" :only-added="field.onlyAdded" :model-value="of[field.key] || ''" @update:model-value="set" />
  <IconChoice v-else-if="field.kind === 'icon'" :label="field.label" :model-value="of[field.key] || ''" @update:model-value="set" />
  <IconChoice v-else-if="field.kind === 'figure'" :label="field.label" :figures="field.figures" :model-value="of[field.key] || ''" @update:model-value="set" />
  <label v-else-if="field.kind === 'moment'" class="st-row"><span class="st-label">{{ field.label }}</span><input type="datetime-local" :value="(of[field.key] || '').replace(' ', 'T')" @change="setMoment($event.target.value)"></label>
  <PanelText v-else-if="field.kind === 'film'" :label="field.label" placeholder="https://www.youtube.com/watch?v=..." :hint="of.film ? '' : t('Copy it from the page of the film.')" :model-value="filmAddress(of)" @update:model-value="setFilm" />
  <LineList v-else-if="field.kind === 'list'" v-slot="{line, at: place, set: setLine}" :field="field" :model-value="of[field.key] || []" @edit="({lines: next, key}) => setLines(next, key)"><piece-field v-for="one in askedOf(line, place)" :key="one.key" :field="one" :of="line" :everywhere="everywhere" :lines="of[field.key]" :at="place" @set="({more, key}) => setLine(more, key)" @lines="(next) => setLines(next)" /></LineList>
  <RecordChoice v-else-if="field.kind === 'record' || field.kind === 'records'" :label="field.label" :hint="field.hint" :model="field.model" :many="field.kind === 'records'" :model-value="of[field.key]" @update:model-value="set" />
  <FormPeople v-else-if="field.kind === 'people'" :label="field.label" :model-value="of[field.key]" @update:model-value="set" />
  <QuestionRule v-else-if="field.kind === 'rule'" :label="field.label" :lines="lines" :at="at" @lines="$emit('lines', $event)" />
  <TableCells v-else-if="field.kind === 'table'" :label="field.label" :model-value="of[field.key] || []" @edit="({lines: next, key}) => $emit('set', {more: {[field.key]: next}, key})" />
</template>
