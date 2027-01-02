<script>
// The panel for the words of a printed document: typing them, what they are (a paragraph, a heading, a list), how the chosen ones or all
// of them look, and fields between them. The words stand in a plain box, a field in them by its name in brackets; how they look is seen on
// the sheet.
import { computed, ref, watch } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import FieldChoice from './FieldChoice.vue'
import PaperColors from './PaperColors.vue'
import { MOST_LETTERS, isPath } from './paper.js'
import { printedAs, printingOf, writtenAs } from './paperchanges.js'
import { sideChoices, sideOf, sizeWords } from './paperlooks.js'
import { usePaperPart } from './paperpart.js'
import { canBeTyped, isPoints, lookedSo, looksWithin, withField } from './runs.js'

const MARKS = { bold: 'bold', italic: 'italic', underlined: 'underline' } // each with its picture

export default {
  name: 'PaperWords',
  components: { FieldChoice, PanelPick, PaperColors, StudioIcon },
  props: { printing: Object }, // the runs of the part and its words (printingOf)
  emits: ['typed'],

  setup(props, { expose }) {
    expose({})
    const { screen, documents, node, tag, isLabels, change, set } = usePaperPart() // on a label all words look the same
    const { nameInWords } = documents
    const canType = computed(() => canBeTyped(node.value))
    // `make`: from the runs as they are wanted now to others.
    const say = (make) => change((changes, picked) => printedAs(changes, picked, { runs: make(printingOf(changes, picked, screen.shipped).runs) }, screen.shipped))

    // Which letters are chosen in the box, from one to another; none are where both are the same.
    const chosen = ref([0, 0])
    const choose = ({ target }) => {
      chosen.value = [target.selectionStart, target.selectionEnd]
    }
    watch(() => screen.picked, () => (chosen.value = [0, 0]))
    const isSome = computed(() => chosen.value[0] < chosen.value[1])
    const looks = computed(() => looksWithin(props.printing.runs, ...chosen.value, nameInWords))
    const look = (name, value) => say((now) => lookedSo(now, ...chosen.value, { [name]: value }, nameInWords))
    // Without any chosen it is the look of the whole part, which a list does not have.
    const isWhole = computed(() => !isSome.value && !isPoints(tag.value))
    const lookNow = (name) => (isWhole.value && node.value.attrs[name]) || looks.value[name] || ''
    const setLook = (name, value) => (isWhole.value ? set(name, value) : look(name, value))

    const isAsking = ref(false)
    const putField = ({ name }) => {
      isAsking.value = false
      const type = isPath(name) ? '' : screen.fields[name]?.type
      const widget = { monetary: 'monetary', datetime: 'date' }[type]
      say((now) => withField(now, chosen.value[1], { field: name, ...(widget ? { widget } : {}) }, nameInWords))
    }

    const KINDS = [['p', t('A paragraph')], ['h1', t('A large heading')], ['h2', t('A heading')], ['h3', t('A small heading')], ['ul', t('A list with dots')], ['ol', t('A list with numbers')]]
    const setKind = (kind) => change((changes, picked) => writtenAs(changes, picked, kind))
    const sizes = Object.entries(sizeWords()).map(([value, called]) => [value === 'normal' ? '' : value, called])
    const marks = [['bold', t('Bold')], ['italic', t('Italic')], ['underlined', t('Underlined')]]
    return { screen, node, tag, isLabels, canType, choose, isSome, looks, look, lookNow, setLook, isAsking, putField, KINDS, setKind, sides: sideChoices(), sideOf, sizes, marks, MARKS, isPoints, set, MOST_LETTERS, t }
  },
}
</script>

<template>
  <p v-if="!canType" class="st-hint">{{ t('Only their app can write these words anew: something in them is there for some people only, or looks a way of its own.') }}</p>
  <template v-else>
    <label class="st-row"><span class="st-label">{{ isPoints(tag) ? t('The points, each on a line of its own') : t('The words') }}</span>
      <textarea rows="4" :maxlength="MOST_LETTERS" :value="printing.words" @input="$emit('typed', $event.target.value)" @select="choose" @keyup="choose" @click="choose" @blur="choose" />
      <small>{{ t('They are printed as you write them, for customers of every language.') }}</small></label>
    <div v-if="!isLabels" class="st-choices" role="group" :aria-label="t('How the words look')"><button v-for="[name, called] in marks" :key="name" type="button" :class="{on: looks[name]}" :aria-pressed="Boolean(looks[name])" :title="called" :aria-label="called" @mousedown.prevent @click="look(name, !looks[name])"><StudioIcon :name="MARKS[name]" /></button></div>
    <p v-if="!isLabels" class="st-hint">{{ isSome ? t('For the letters you have chosen.') : t('For all of them. Choose some letters above to change those alone.') }}</p>
    <button type="button" class="st-button" @mousedown.prevent @click="isAsking = true"><StudioIcon name="plus" />{{ t('Put a field in') }}</button>
    <template v-if="!isLabels">
      <PanelPick :label="t('Size')" :model-value="lookNow('size') === 'normal' ? '' : lookNow('size')" :choices="sizes" listed @update:model-value="setLook('size', $event)" />
      <PaperColors :label="t('Colour')" :model-value="lookNow('color')" @update:model-value="setLook('color', $event)" />
      <PaperColors :label="t('Behind them')" behind :model-value="lookNow('ground')" @update:model-value="setLook('ground', $event)" />
    </template>
  </template>
  <PanelPick v-if="screen.picked.added" :label="t('What it is')" :model-value="tag" :choices="KINDS" listed @update:model-value="setKind" />
  <PanelPick v-if="!isPoints(tag) && !isLabels" :label="t('Where they stand')" :model-value="sideOf(node)" :choices="sides" @update:model-value="set('align', $event)" />
  <FieldChoice v-if="isAsking" kind="words" @close="isAsking = false" @done="putField" />
</template>
