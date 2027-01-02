<script>
// Asks which field a new part of a printed document shows, also one of a linked record. A table is asked two things: which lines, and what
// of each line.
import { computed, ref, shallowRef } from 'vue'

import { fieldsOf } from '@client/shared/exchange.js'
import { isMany } from '@client/shared/format.js'
import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { foundFields } from '../kit/known-words.js'
import { useSide } from '../kit/own-side.js'
import LinkedFields from './LinkedFields.vue'
import { canBeCode } from './codes.js'
import { pictureFor } from './fields.js'
import { isLink, useLinked, withLabels } from './linked.js'
import { MOST_COLUMNS, isPrinted } from './paper.js'

const TITLES = { fact: () => t('Which fact?'), text: () => t('Which text?'), words: () => t('Which field?'), barcode: () => t('What is in the barcode?'), qrcode: () => t('What is in the QR code?') }
// What the field of each kind of part can be.
const isAnswer = (field) => isPrinted(field) && field.type !== 'one2many'
const isCoded = (field) => isPrinted(field) && canBeCode(field)
const FITS = { table: (field) => isPrinted(field) && isMany(field) && !field.file, barcode: isCoded, qrcode: isCoded }

export default {
  name: 'FieldChoice',
  directives: { focus },
  components: { DialogBox, LinkedFields, StudioIcon },
  props: { kind: String }, // kind: 'fact', 'text', 'table', 'words' for one in a sentence, 'barcode' or 'qrcode'
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const side = useSide()
    const isForTable = props.kind === 'table'
    const fits = FITS[props.kind] || isAnswer
    const find = ref('')
    const table = ref('') // the field with the lines, once it is chosen
    const inLines = shallowRef([])
    const columns = ref([])
    const called = ref({}) // the columns that are of linked records, by their paths
    const offered = computed(() => (table.value ? inLines.value : Object.values(side.fields).filter(fits)))
    const listed = computed(() => foundFields(find.value, offered.value))
    const links = computed(() => (isForTable && !table.value ? [] : table.value ? inLines.value : Object.values(side.fields)).filter((field) => isPrinted(field) && isLink(field)))
    const linked = useLinked(() => links.value, find, isForTable ? isPrinted : fits)
    const choose = (field) => {
      if (!isForTable) {
        return emit('done', withLabels({ tag: 'field', name: field.name }, [field]))
      }
      if (table.value) {
        const without = columns.value.filter((name) => name !== field.name)
        columns.value = without.length < columns.value.length ? without : columns.value.length < MOST_COLUMNS ? [...without, field.name] : without
        called.value = field.called ? { ...called.value, [field.name]: field.called } : called.value
        return undefined
      }
      return attempt(async () => {
        const all = await fieldsOf(field.model)
        inLines.value = all.filter((one) => isPrinted(one) && !isMany(one) && one.name !== field.inverse)
        find.value = ''
        table.value = field.name
      })
    }
    const labelOf = (name) => called.value[name] || inLines.value.find((field) => field.name === name)?.label || name
    const done = () => columns.value.length && emit('done', withLabels({ tag: 'field', name: table.value, columns: columns.value }, columns.value.map((name) => ({ name, called: called.value[name] }))))
    const title = computed(() => (isForTable ? (table.value ? t('What stands in the table?') : t('Which lines?')) : TITLES[props.kind]()))
    return { isForTable, find, table, columns, listed, links, linked, choose, labelOf, done, title, pictureFor, MOST_COLUMNS, t }
  },
}
</script>

<template>
  <DialogBox :title="title" @close="$emit('close')">
    <div :key="table" class="st-page st-picker">
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" v-focus type="text" :placeholder="t('Find a field')"></label>
      <p v-if="!linked.into && !listed.length && !(find ? linked.found : links).length" class="st-hint">{{ find ? t('No field is called that.') : isForTable ? t('There is nothing here that could be printed as a table.') : t('There is no field here that fits.') }}</p>
      <div class="st-offers">
        <template v-if="!linked.into"><button v-for="field in listed" :key="field.name" type="button" class="st-choice" :class="{on: columns.includes(field.name)}" :aria-pressed="columns.includes(field.name)" @click="choose(field)"><StudioIcon :name="columns.includes(field.name) ? 'tick' : pictureFor(field)" />{{ field.label }}</button></template>
        <LinkedFields :linked="linked" :links="find ? [] : links" :chosen="columns" @choose="choose" />
      </div>
      <p v-if="table" class="st-hint" aria-live="polite">{{ columns.length ? t('From left to right: {0}', columns.map(labelOf).join(', ')) : t('Choose what is to stand in the columns, at most {0}.', MOST_COLUMNS) }}</p>
    </div>
    <template #foot>
      <button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button v-if="table" type="button" class="btn primary" :disabled="!columns.length" @click="done">{{ t('Add') }}</button>
    </template>
  </DialogBox>
</template>
