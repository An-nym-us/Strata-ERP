<script>
import { computed, inject, nextTick, onBeforeMount, onMounted, provide, reactive, ref, watch } from 'vue'

import { isUnfilled, keptAnswers, reactions } from '../forms/editing.js'
import { goToEmptyCell } from '../forms/lines.js'
import { cellLook, widthOf } from '../lists/cut-text.js'
import { showWarning } from '../shared/store.js'
import { buttonsIn, isCellEmpty } from '../views/views.js'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'
import FieldWidget from './FieldWidget.vue'
import LineFields from '../forms/LineFields.vue'
import RecordCard from '../lists/RecordCard.vue'
import RowButtons from '../lists/RowButtons.vue'

// One line: its cells are fields like any others, working on the line's values. The model reacts to what is typed (its
// onchange methods), so the unit of a product is there before anything is saved. On a phone (`card` says what stands
// where) it is a card, and a press opens a sheet with its fields one under the other; a line just made `starts` in it.
// The line is its list's: `change(line, values)` puts values into it, also when an answer comes after the row left the screen.
export default {
  name: 'X2manyRow',

  components: {
    DialogBox, RecordCard, RowButtons,

    get FieldWidget() {
      return FieldWidget // each draws the other: it is there once both are read
    },

    get LineFields() {
      return LineFields // each draws the other: it is there once both are read
    },
  },

  props: {
    cells: Array, run: Function, // its columns and the buttons between them (views.js rowCells), and what a press of one does: run(node, line)
    line: Object, change: Function, columns: Array, fields: Object, model: String, editable: Boolean, removable: Boolean,
    beside: Object, // what its record's list gives its reactions (editing.js)
    passed: Object, // values it shows of its record as that stands in the form, in place of its own
    card: Object, starts: Boolean, picking: Boolean, picked: Boolean,
  },

  emits: ['remove', 'pick'],

  setup(props, { emit, expose }) {
    expose({})
    const parent = inject('form')
    const values = computed(() => ({ ...props.line.values, ...props.passed }))
    // What the model sets in answer to the field `name`; saving the record waits for it.
    function react(name) {
      const { line } = props
      const cell = `${line.key}/${name}`
      parent.unheard?.delete(cell)
      const answered = reactions(props.model, line.id, line.values, props.fields, Object.keys(line.values), name, props.beside)
        .then(({ values: answers, warning, unanswered }) => {
          if (unanswered && !line.removed) {
            parent.unheard?.set(cell, () => react(name)) // saving asks again
          } else if (!line.removed) {
            props.change(line, keptAnswers(answers, Object.keys(line.values).filter((key) => !(line.beside || []).includes(key)), props.fields))
            showWarning(warning)
          }
        })
      const settled = () => answered
      parent.waits.add(settled)
      return answered.finally(() => parent.waits.delete(settled)) // whatever became of it, it holds up no saving
    }
    provide(
      'form',
      reactive({
        model: computed(() => props.model),
        fields: computed(() => props.fields),
        values,
        parent,
        locked: computed(() => !props.editable),
        inLine: true, // a line's numbers do not count up from zero when it is drawn
        busy: computed(() => parent.busy),
        lines: {},
        lineFields: {},
        tabs: {},
        setValue(name, value) {
          props.change(props.line, { [name]: value })
        },
        commit: react,
        press() {},
      }),
    )
    // A saved line opens in its own form, one screen deeper: a press anywhere on one that is only read, an arrow on one typed in.
    const opens = computed(() => Boolean(props.line.id && parent.openLink))
    const open = () => parent.openLink(props.model, props.line.id)
    const press = () => opens.value && !props.editable && open()
    const typing = ref(false) // its sheet is open
    onBeforeMount(() => (typing.value = Boolean(props.starts)))
    const tap = () => (opens.value && !props.editable ? open() : (typing.value = true))
    const remove = () => {
      typing.value = false
      emit('remove')
    }
    const names = computed(() => ({ ...values.value, parent: parent.values })) // what the condition of a cell may name
    // The column of the cell that held up saving, until something is typed in it.
    const lacking = computed(() => {
      const cell = parent.lacking
      return cell && cell.key === props.line.key && isUnfilled(props.line.values[cell.column], props.fields[cell.column]) ? cell.column : ''
    })
    // The person is brought to it once for each save it held up, also when its page of the form is only drawn for that.
    const goThere = async () => {
      const cell = parent.lacking
      if (lacking.value && !cell.reached) {
        cell.reached = true
        typing.value = Boolean(props.card)
        await nextTick()
        goToEmptyCell()
      }
    }
    watch(() => parent.lacking, goThere, { flush: 'post' })
    onMounted(goThere)
    // Its buttons, which stand in cells of their own, or together on its card.
    const ofCard = computed(() => buttonsIn(props.cells))
    const pressHere = (node) => props.run(node, props.line)
    return { parent, ofCard, pressHere, isCellEmpty, cellLook, widthOf, names, lacking, opens, open, press, typing, tap, remove, t }
  },
}
</script>

<template>
  <RecordCard v-if="card" :class="{lacks: lacking}" :card="card" :record="names" :picking="picking" :picked="picked" @click="tap" @keyup.enter.self="tap">
    <button v-if="picking" class="list-card-pick" type="button" :aria-label="t('Select')" @click.stop="$emit('pick')" />
    <RowButtons v-if="ofCard.length" :buttons="ofCard" :values="names" :press="pressHere" :disabled="parent.busy" />
    <DialogBox v-if="typing" :title="line.id ? t('Line') : t('New line')" @close="typing = false">
      <LineFields :columns="columns.filter((column) => !isCellEmpty(column, names))" :values="line.values" :lacking="lacking" />
      <template #foot><button v-if="removable && editable" class="btn danger quiet" type="button" @click="remove">{{ t('Remove') }}</button><button v-if="opens" class="btn" type="button" @click="open">{{ t('Open') }}</button><button class="btn primary" type="button" @click="typing = false">{{ t('Done') }}</button></template>
    </DialogBox>
  </RecordCard>
  <tr v-else :class="{'record-row': opens && !editable}" @click="press">
    <slot />
    <template v-for="{key, column, buttons} in cells" :key="key">
      <td v-if="column" :class="[cellLook(column.field), {lacking: lacking === column.name}]" :style="widthOf(column)"><FieldWidget v-if="!isCellEmpty(column, names)" :node="column.node" /></td>
      <td v-else class="row-act" @click.stop><RowButtons :buttons="buttons" :values="names" :press="pressHere" :disabled="parent.busy" /></td>
    </template>
    <td v-if="editable" class="line-x"><button v-if="opens" class="inline rel-open" type="button" :title="t('Open')" :aria-label="t('Open')" @click="open">→</button><button v-if="removable" class="tag-x" type="button" :aria-label="t('Remove line')" @click="$emit('remove')">×</button></td>
  </tr>
</template>
