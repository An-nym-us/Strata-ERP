<script>
// The lines of a record (a one2many field) inside its form: an order's lines,
// a contact's orders. Drawn from the <list> written inside the field, or from
// the other model's own list view. With editable="bottom" the lines are typed
// in place and saved with the record. A new line starts with what the field's context gives it
// (context="{'default_location_id': location_id}"). The buttons in the list's <header> are for the
// lines ticked, as those of a list of its own are for the rows picked there; one among its columns is for its line alone. A grip (widget="handle") puts a line elsewhere:
// the lines' numbers follow and are saved with the record. On a phone the lines are cards, as the
// records of a list are, and one is typed in on a sheet of its own (X2manyRow.vue).
import { computed, inject, markRaw, nextTick, onMounted, reactive } from 'vue'

import { session } from '../server/api.js'
import { namesIn, startingValues } from '../forms/editing.js'
import { cardFields } from '../lists/card-fields.js'
import { device } from '../shared/device.js'
import { isMany, isNumber } from '../shared/format.js'
import { formatNumber } from '../server/moments.js'
import { currenciesOfRecord, sharedCurrency, withCurrencies } from '../shared/money.js'
import { attempt, currencyOf, loadViews, showWarning } from '../shared/store.js'
import { written } from '../views/pyexpr.js'
import { gripIn, movedTo, numbersInOrder, withoutGrip } from '../lists/row-order.js'
import { useShownColumns } from '../lists/shown-columns.js'
import { totalOfLines, totalText, totalledBy, wordsOfTotal } from '../lists/totals.js'
import { widthOf } from '../lists/cut-text.js'
import { columnsInUse, forTicked, listColumns, offered, rowCells, rowNames } from '../views/views.js'
import { t } from '../shared/texts.js'
import CardTotals from '../lists/CardTotals.vue'
import ColumnsMenu from '../lists/ColumnsMenu.vue'
import FieldCard from '../debug/FieldCard.vue'
import RowGrip from '../lists/RowGrip.vue'
import X2manyRow from './X2manyRow.vue'

const SHOWN = 200 // lines read at once; a record with more shows how many are left out

let lastKey = 0
// What Vue knows a line by: a number no line has had yet.
const newKey = () => {
  lastKey += 1
  return lastKey
}

export default {
  name: 'X2manyList',

  components: {
    CardTotals, ColumnsMenu, FieldCard, RowGrip,

    get X2manyRow() {
      return X2manyRow // each draws the other: it is there once both are read
    },
  },

  props: { node: Object, field: Object, readonly: Boolean },

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const name = computed(() => props.field.name) // another field's lines are another list's (its key, FieldWidget.vue)
    // `arch`: the list its columns come from; `ticked`: the ids of the saved lines a button in its header is for.
    const state = reactive({ arch: null, fields: {}, editable: false, ready: false, hiddenCount: 0, may: {}, ticked: [], added: 0 }) // added: the key of the line just made
    const parentNames = computed(() => ({ parent: form.values }))
    // The column that points back at this record says nothing here. What is hidden follows the record's values as they are typed.
    const every = computed(() => (state.arch ? listColumns(state.arch, state.fields, parentNames.value).filter((column) => column.name !== props.field.inverse && !isMany(column.field)) : []))
    const lines = computed(() => (form.lines[name.value] || []).filter((line) => !line.removed))
    const { shown: columns, optional, chosen, toggle: toggleColumn } = useShownColumns(() => `${form.model}/${name.value}`, () => columnsInUse(withoutGrip(every.value), lines.value.map((line) => ({ ...line.values, ...parentNames.value }))))
    const card = computed(() => cardFields(columns.value))
    // Lines are typed in place only by someone who may change records of their model.
    const canEdit = computed(() => state.editable && !props.readonly && state.may.write === true)

    // The number the lines stand in order by, for whoever may change it; not where some lines are left out: theirs would clash.
    const grip = computed(() => (canEdit.value && !state.hiddenCount ? gripIn(every.value) : null))
    let before = null // the lines as they stood when one was picked up
    const moveLine = (line, steps) => {
      const shown = lines.value
      const from = shown.indexOf(line)
      const to = from + steps
      if (to < 0 || to >= shown.length) {
        return
      }
      before ||= form.lines[name.value]
      form.lines[name.value] = [...movedTo(shown, from, to), ...before.filter((one) => one.removed)]
    }
    const putBack = () => {
      form.lines[name.value] = before || form.lines[name.value]
      before = null
    }
    const keepOrder = () => {
      if (before) {
        const { name: number } = grip.value
        const numbers = numbersInOrder(lines.value.map((line) => line.values[number] || 0))
        lines.value.forEach((line, at) => (line.values[number] = numbers[at]))
        form.touched += 1
      }
      before = null
    }

    // What a line is read with: the fields its list names, and `beyond` them those that only say how their amounts are written.
    const named = computed(() => rowNames(state.arch, state.fields))
    const needed = computed(() => withCurrencies(named.value, state.fields))
    const beyond = computed(() => needed.value.filter((one) => !named.value.includes(one)))
    onMounted(() =>
      attempt(async () => {
        const inner = props.node.children.find((child) => child.tag === 'list' || child.tag === 'tree')
        const screens = await loadViews(props.field.model, [[false, 'list']])
        state.arch = markRaw(inner || screens.list)
        state.fields = screens.fields
        state.may = offered(state.arch, screens.may) // what the person may do and the list offers
        state.editable = Boolean(state.arch.attrs.editable)
        form.lineFields[name.value] = screens.fields
        if (form.lineLists) {
          // For the form, which looks for what is still empty when it is saved: only for what can be filled in here.
          form.lineLists[name.value] = { columns: () => columns.value, canAdd: () => canEdit.value && state.may.create === true }
        }
        const { lines: held } = form // others stand in their place once the form is read again: these come too late then
        const ids = form.values[name.value] || []
        if (!held[name.value]) {
          const got = ids.length ? await form.ask(props.field.model, 'read', { ids: ids.slice(0, SHOWN), fields: needed.value }) : { records: [] }
          held[name.value] ??= got.records.map((record) => ({ key: newKey(), id: record.id, values: record, original: { ...record }, removed: false, beside: beyond.value }))
        }
        Object.assign(state, { hiddenCount: Math.max(0, ids.length - SHOWN), ready: true })
      }),
    )

    // What the field's context says, of the record's values; an expression that names what is not there says nothing.
    const context = computed(() => written(props.node.attrs.context, { ...namesIn(form), id: form.id || null, active_id: form.id || null, uid: session.user ? session.user.uid : 0 }, {}))
    // A line's reactions are worked out in that context, and as a line of this record once it is saved.
    const beside = computed(() => ({ context: context.value, values: form.id && Object.hasOwn(state.fields, props.field.inverse) ? { [props.field.inverse]: form.id } : {} }))
    const add = () =>
      attempt(async () => {
        const { lines: held } = form
        const { values, warning } = await startingValues(props.field.model, state.fields, needed.value, context.value, { beside: beside.value.values, saved: named.value })
        if (held !== form.lines) {
          return // the form was read again since
        }
        const last = lines.value.at(-1)
        if (grip.value && last) {
          values[grip.value.name] = Math.max(values[grip.value.name] || 0, last.values[grip.value.name] || 0) // it stays the last one
        }
        const key = newKey()
        Object.assign(state, { added: key })
        held[name.value].push({ key, id: 0, values, original: {}, removed: false, beside: beyond.value })
        form.touched += 1
        nextTick().then(() => (state.added = 0)) // its sheet opens once: not again when the lines are drawn anew
        showWarning(warning)
      })
    const buttons = computed(() => forTicked(state.arch, parentNames.value))
    const cells = computed(() => rowCells(state.arch, columns.value, parentNames.value, props.readonly)) // the columns shown, and the buttons between them
    const run = (node, line) => form.pressLine(node, props.field.model, name.value, line)
    const saved = computed(() => lines.value.filter((line) => line.id).map((line) => line.id))
    const picked = computed(() => state.ticked.filter((id) => saved.value.includes(id)))
    const tick = (id) => (state.ticked = state.ticked.includes(id) ? state.ticked.filter((one) => one !== id) : [...state.ticked, id])
    const tickAll = () => (state.ticked = picked.value.length === saved.value.length ? [] : [...saved.value])
    const press = (node) => form.pressLines(node, props.field.model, picked.value)
    const remove = (line) => {
      if (line.id) {
        line.removed = true
      } else {
        form.lines[name.value].splice(form.lines[name.value].indexOf(line), 1)
      }
      form.touched += 1
    }
    const change = (line, values) => {
      Object.assign(line.values, values)
      form.touched += 1
    }
    const passed = computed(() => currenciesOfRecord(state.fields, props.field.inverse, form.values)) // shown in place of the lines' own
    // The totals of the lines as they stand on the screen, typed or saved: { name: { label, words, text } }. None where some lines
    // are not read, whose numbers would be missing in them.
    const totals = computed(() => {
      const wanted = state.hiddenCount ? [] : columns.value.filter(totalledBy)
      const records = lines.value.map((line) => ({ ...line.values, ...passed.value }))
      const added = wanted.map((column) => {
        const currency = currencyOf(sharedCurrency(column.field, records))
        return { column, currency, total: totalOfLines(column, records.map((values) => values[column.name]), currency) }
      })
      return added.filter((one) => one.total !== null).map(({ column, currency, total }) => ({ name: column.name, label: column.label, words: wordsOfTotal(column), text: totalText(total, column, currency) }))
    })
    const totalUnder = (column) => totals.value.find((one) => one.name === column.name)
    // What the lines are to X2manyRow.vue, drawn as a row or as a card.
    const kept = computed(() => ({ change, run, cells: cells.value, columns: columns.value, fields: state.fields, beside: beside.value, passed: passed.value, model: props.field.model, editable: canEdit.value, removable: state.may.unlink === true }))
    return { form, state, device, card, kept, cells, columns, optional, chosen, toggleColumn, lines, grip, moveLine, putBack, keepOrder, canEdit, beside, buttons, saved, picked, tick, tickAll, press, add, remove, totals, totalUnder, widthOf, isNumber, formatNumber, t }
  },
}
</script>

<template>
  <div class="lines">
    <div v-if="state.ready && buttons.length" class="lines-acts">
      <button v-for="(button, at) in buttons" :key="at" class="btn" type="button" :disabled="!picked.length || form.busy" @click="press(button)">{{ button.attrs.string || button.attrs.name }}</button>
      <span v-if="picked.length" class="muted">{{ t('{0} selected', formatNumber(picked.length)) }}</span>
    </div>
    <div v-if="state.ready && device.phone" class="cards">
      <X2manyRow v-for="line in lines" :key="line.key" v-bind="kept" :line="line" :card="card" :starts="line.key === state.added" :picking="buttons.length > 0 && line.id > 0" :picked="picked.includes(line.id)" @pick="tick(line.id)" @remove="remove(line)" />
      <CardTotals :totals="totals" />
    </div>
    <ColumnsMenu v-if="state.ready" :optional="optional" :chosen="chosen" @pick="toggleColumn" />
    <div v-if="state.ready && !device.phone" class="lines-frame">
      <table class="grid inner" :class="{picking: buttons.length, chosen: optional.length}">
        <thead>
          <tr>
            <th v-if="grip" class="grip-cell" />
            <th v-if="buttons.length" class="check"><input type="checkbox" :checked="saved.length > 0 && picked.length === saved.length" :disabled="!saved.length" :aria-label="t('Select all')" @change="tickAll"></th>
            <template v-for="{key, column} in cells" :key="key"><FieldCard v-if="column" tag="th" :class="{num: isNumber(column.field), narrow: column.width}" :style="widthOf(column)" :field="column.field" :attrs="column.node.attrs" :model="field.model">{{ column.label }}</FieldCard><th v-else class="row-act" /></template>
            <th v-if="canEdit" class="line-x" />
          </tr>
        </thead>
        <tbody>
          <X2manyRow v-for="line in lines" :key="line.key" v-bind="kept" :line="line" @remove="remove(line)"><td v-if="grip" class="grip-cell"><RowGrip @move="moveLine(line, $event)" @keep="keepOrder" @back="putBack" /></td><td v-if="buttons.length" class="check" @click.stop><input v-if="line.id" type="checkbox" :checked="picked.includes(line.id)" :aria-label="t('Select')" @change="tick(line.id)"></td></X2manyRow>
        </tbody>
        <tfoot v-if="totals.length">
          <tr><td v-if="grip" /><td v-if="buttons.length" /><td v-for="{key, column} in cells" :key="key" :class="{num: column && isNumber(column.field)}"><template v-if="column && totalUnder(column)"><span class="total-words">{{ totalUnder(column).words }}</span> {{ totalUnder(column).text }}</template></td><td v-if="canEdit" /></tr>
        </tfoot>
      </table>
    </div>
    <div v-if="state.hiddenCount" class="lines-more muted">+ {{ formatNumber(state.hiddenCount) }}</div>
    <button v-if="state.ready && canEdit && state.may.create" class="add-line btn link" type="button" @click="add">{{ t('Add a line') }}</button>
  </div>
</template>
