<script>
// One field of a record, to read or to type in, by the field's type. It works
// with whatever form it is inside: the record's form, or a line of a list in it.
import { computed, inject } from 'vue'

import { digitsOf, formatValue, hoursFrom, hoursText, isMany, isNumber } from '../shared/format.js'
import { currencyIn } from '../shared/money.js'
import { pictureSize } from '../files/picture-size.js'
import { session } from '../server/api.js'
import { languageName } from './letter-text.js'
import { CHOICES, COPIES, DAYS, LINKS, lookOf, textOfValue } from './looks.js'
import { namesIn } from '../forms/editing.js'
import { domainOf, linkOptions, optionsOf, placeholderField } from '../views/views.js'
import { holds, writtenDomain } from '../views/pyexpr.js'
import { state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import ChoiceButtons from './ChoiceButtons.vue'
import CopyButton from '../shared/CopyButton.vue'
import CountUp from '../shared/CountUp.vue'
import DateField from './DateField.vue'
import DateRange from './DateRange.vue'
import DocumentLook from '../documents/DocumentLook.vue'
import FieldValue from './FieldValue.vue'
import FilesField from '../files/FilesField.vue'
import JobMark from '../jobs/JobMark.vue'
import LetterText from './LetterText.vue'
import LinkChoice from './LinkChoice.vue'
import LinkField from './LinkField.vue'
import Many2manyCheckboxes from './Many2manyCheckboxes.vue'
import Many2manyTags from './Many2manyTags.vue'
import Many2oneField from './Many2oneField.vue'
import PercentBox from './PercentBox.vue'
import PictureField from '../files/PictureField.vue'
import RadioChoice from './RadioChoice.vue'
import ReferenceField from './ReferenceField.vue'
import RoleRights from '../people/RoleRights.vue'
import RolesPicker from '../people/RolesPicker.vue'
import StageBar from './StageBar.vue'
import X2manyList from './X2manyList.vue'

// Widgets drawn alike in a form, a list and on a card.
const DRAWN = ['priority', 'state_selection', 'project_task_state_selection', 'color_picker', 'kanban_color_picker', 'percentpie', 'dashboard_graph']
const DRAWN_LOOKS = ['boolean_toggle', 'progressbar']
// Those that are drawn alike only where the field is read.
const READ_LOOKS = [...LINKS, ...COPIES, 'daterange']
const UNCOUNTED = ['float_time', 'percentage'] // numbers that read as something else, and do not count up

export default {
  name: 'FieldWidget',

  components: {
    ChoiceButtons, CopyButton, CountUp, DateField, DateRange, DocumentLook, FieldValue, FilesField, JobMark, LetterText, LinkChoice, LinkField,
    Many2manyCheckboxes, Many2manyTags, Many2oneField, PercentBox, PictureField, RadioChoice, ReferenceField, RoleRights, RolesPicker, StageBar,

    get X2manyList() {
      return X2manyList // each draws the other: it is there once both are read
    },
  },

  props: { node: Object, onlyRead: Boolean },

  // onlyRead: shown, whoever may change it (a number on a button)
  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const attrs = computed(() => props.node.attrs)
    const name = computed(() => props.node.attrs.name)
    const field = computed(() => form.fields[name.value])
    const value = computed(() => form.values[name.value])
    const names = computed(() => namesIn(form)) // what its conditions may name
    const readonly = computed(() => props.onlyRead || form.locked || field.value.readonly || holds(attrs.value.readonly, names.value))
    const required = computed(() => field.value.required || holds(attrs.value.required, names.value))
    const look = computed(() => lookOf(attrs.value, field.value))
    const drawn = computed(() => DRAWN.includes(attrs.value.widget) || DRAWN_LOOKS.includes(look.value))
    const readLook = computed(() => readonly.value && ((attrs.value.widget === 'badge' && !isMany(field.value) && field.value.type !== 'boolean') || READ_LOOKS.includes(look.value)))
    // All choices in sight take more room than a line of a table has.
    const inSight = computed(() => (!readonly.value && !form.inLine && CHOICES.includes(look.value) ? look.value : ''))
    const horizontal = computed(() => Boolean(optionsOf(attrs.value).horizontal))
    const size = computed(() => pictureSize(attrs.value))
    // The same field without its look: the usual box, inside or beside what the look draws.
    const plain = computed(() => ({ ...props.node, attrs: { ...attrs.value, widget: '' } }))
    const shown = computed(() => textOfValue(value.value, field.value, attrs.value, form.values))
    const currency = computed(() => currencyIn(field.value, form.values))
    const counts = computed(() => readonly.value && isNumber(field.value) && !UNCOUNTED.includes(attrs.value.widget) && typeof value.value === 'number')
    const set = (next, bDone = true) => {
      form.setValue(name.value, next)
      if (bDone) {
        form.commit(name.value)
      }
    }
    const setNumber = (event) => set(event.target.value === '' ? null : Number(event.target.value), false)
    // What is typed as a time and is none leaves the hours as they were.
    const setHours = (event) => {
      const hours = hoursFrom(event.target.value)
      set(hours === null && event.target.value.trim() ? value.value : hours)
      event.target.value = hoursText(value.value)
    }
    const done = () => form.commit(name.value)
    const showNumber = (number) => formatValue(number, field.value, 'second', currency.value)
    // Beside a password stands whether one is kept, in the field its options name: it never comes to the screen itself.
    const kept = computed(() => form.values[(/'kept':\s*'(\w+)'/u.exec(attrs.value.options || '') || [])[1]])
    const within = () => writtenDomain(domainOf(attrs.value, field.value), namesIn(form))
    const link = computed(() => linkOptions(attrs.value))
    // The grey text of an empty field: what the record says in the field the view names for it, else the view's own words.
    const placeholder = computed(() => {
      const from = form.fields[placeholderField(attrs.value)]
      return (from && textOfValue(form.values[from.name], from, {}, form.values)) || attrs.value.placeholder
    })
    // The model a text for emails is used on, where the person may see such records: chosen beside the text, or in the form its line is in.
    const textOf = computed(() => {
      const place = [form, form.parent].find((one) => one && one.fields.model && one.values.model)
      return place && place.fields.model.selection.some((choice) => choice.value === place.values.model) ? place.values.model : ''
    })
    return { names, look, drawn, readLook, inSight, horizontal, size, plain, currency, counts, COPIES, DAYS, LINKS, languageName, session, state, textOf, within, link, placeholder, kept, form, attrs, field, value, readonly, required, shown, showNumber, set, setNumber, setHours, hoursText, done, isNumber, digitsOf, t }
  },
}
</script>

<template>
  <span v-if="!field" class="muted">{{ attrs.name }}</span>
  <StageBar v-else-if="attrs.widget === 'statusbar' && (field.selection || field.type === 'many2one')" :field="field" :attrs="attrs" :value="value" :readonly="readonly" />
  <DocumentLook v-else-if="attrs.widget === 'document_look'" :field="field" :model-value="value" :readonly="readonly" @update:model-value="set" />
  <span v-else-if="attrs.widget === 'color' && !readonly" class="f-color"><input type="color" :value="value || '#000000'" :aria-label="field.label" @input="set($event.target.value, false)" @change="done"><span class="muted">{{ value }}</span></span>
  <PictureField v-else-if="field.file === 'image'" :class="attrs.class || null" :model-value="value" :readonly="readonly" :round="attrs.widget === 'avatar'" :size="size" :label="field.label" @update:model-value="set" />
  <span v-else-if="attrs.widget === 'job_progress'" class="f-read"><JobMark :progress="value" words /></span>
  <LetterText v-else-if="attrs.widget === 'letter_text'" :model-value="value || ''" :model="textOf" :single="field.type === 'char'" :readonly="readonly" :placeholder="placeholder" :label="field.label" @update:model-value="set($event || null, false)" @done="done" />
  <div v-else-if="attrs.widget === 'letter_example'" class="letter-example"><template v-if="value"><b>{{ value.split('\n\n')[0] }}</b>{{ value.split('\n\n').slice(1).join('\n\n') }}</template><span v-else class="muted">{{ t('There is no record to show it on yet.') }}</span></div>
  <span v-else-if="attrs.widget === 'language' && !readonly" class="f-language"><input type="text" class="f-input" :value="value || ''" placeholder="fr" maxlength="12" list="languages" @input="set($event.target.value.trim() || null, false)" @change="done"><span class="muted">{{ value ? languageName(value, session.lang) || t('There is no such language.') : '' }}</span><datalist id="languages"><option v-for="one in state.languages" :key="one" :value="one">{{ languageName(one, session.lang) }}</option></datalist></span>
  <FilesField v-else-if="field.file" :model-value="field.file === 'files' ? value || [] : value ? [value] : []" :several="field.file === 'files'" :readonly="readonly" :hint="attrs.placeholder" @update:model-value="set(field.file === 'files' ? $event : $event[0] || null)" />
  <FieldValue v-else-if="drawn" :field="field" :attrs="attrs" :value="value" :record="names" :may="!readonly" @edit="set" />
  <span v-else-if="readLook" class="f-read" :class="{lines: field.type === 'text' && !form.inLine}"><FieldValue :field="field" :attrs="attrs" :value="value" :record="form.values" /></span>
  <X2manyList v-else-if="field.type === 'one2many'" :key="field.name" :node="node" :field="field" :readonly="readonly" />
  <RolesPicker v-else-if="field.type === 'many2many' && attrs.widget === 'roles'" :field="field" :model-value="value || []" :readonly="readonly" @update:model-value="set" />
  <RoleRights v-else-if="field.type === 'json' && attrs.widget === 'role_rights'" :value="value" />
  <Many2manyCheckboxes v-else-if="inSight && field.type === 'many2many'" :field="field" :model-value="value || []" :label="field.label" :within="within" @update:model-value="set"><FieldWidget :node="plain" /></Many2manyCheckboxes>
  <LinkChoice v-else-if="inSight && field.type === 'many2one'" :field="field" :model-value="value" :look="inSight" :horizontal="horizontal" :required="required" :label="field.label" :within="within" @update:model-value="set"><FieldWidget :node="plain" /></LinkChoice>
  <Many2manyTags v-else-if="field.type === 'many2many'" :field="field" :model-value="value || []" :readonly="readonly" :placeholder="placeholder" :within="within" :letters="link.letters" @update:model-value="set" />
  <Many2oneField v-else-if="field.type === 'many2one'" :field="field" :link="link" :model-value="value" :readonly="readonly" :required="required" :placeholder="placeholder" :within="within" @update:model-value="set" />
  <ReferenceField v-else-if="field.type === 'reference'" :field="field" :link="link" :model-value="value" :readonly="readonly" :required="required" :placeholder="placeholder" @update:model-value="set" />
  <input v-else-if="field.type === 'boolean'" type="checkbox" class="f-check" :checked="Boolean(value)" :disabled="readonly" @change="set($event.target.checked)">
  <CountUp v-else-if="counts" class="f-read num" :value="value" :show="showNumber" :digits="digitsOf(field, currency)" :arrive="!form.inLine" :place="form.inLine ? '' : `${form.model}/${form.id}/${attrs.name}`" />
  <span v-else-if="readonly" class="f-read" :class="{num: isNumber(field), lines: field.type === 'text' && !form.inLine}">{{ shown }}</span>
  <span v-else-if="COPIES.includes(look)" class="with-copy"><FieldWidget :node="plain" /><CopyButton :text="value" :what="field.label" /></span>
  <LinkField v-else-if="LINKS.includes(look)" :kind="look" :model-value="value" :label="field.label" :placeholder="placeholder" :size="field.size" @update:model-value="set($event, false)" @done="done" />
  <ChoiceButtons v-else-if="inSight === 'selection_badge'" :choices="field.selection" :model-value="value" :label="field.label" :required="required" @update:model-value="set" />
  <RadioChoice v-else-if="inSight" :choices="field.selection" :model-value="value" :label="field.label" :horizontal="horizontal" @update:model-value="set" />
  <select v-else-if="field.type === 'selection'" class="f-input" :value="value ?? ''" @change="set($event.target.value || null)">
    <option v-if="!required || (value ?? null) === null" value="" />
    <option v-for="choice in field.selection" :key="choice.value" :value="choice.value">{{ choice.label }}</option>
  </select>
  <textarea v-else-if="field.type === 'text' || field.type === 'html'" class="f-input" :class="{'has-more': form.inLine && (value || '').includes('\n')}" :rows="form.inLine ? 1 : 3" :value="value ?? ''" :placeholder="placeholder" @input="set($event.target.value, false)" @change="done" @blur="$event.target.scrollTop = 0" />
  <input v-else-if="attrs.widget === 'float_time'" type="text" class="f-input num" :value="hoursText(value)" placeholder="0:00" @change="setHours">
  <PercentBox v-else-if="look === 'percentage'" :model-value="value" :digits="field.digits" :whole="field.type === 'integer'" :label="field.label" :placeholder="placeholder" @update:model-value="set($event, false)" @done="done" />
  <span v-else-if="isNumber(field)" class="number-box" :class="{money: currency}">
    <input type="number" class="f-input num" :step="field.type === 'integer' ? 1 : 'any'" :value="value ?? ''" :placeholder="placeholder" @input="setNumber" @change="done">
    <span v-if="currency" class="money-sign" :class="{before: !currency.after}">{{ currency.sign }}</span>
  </span>
  <DateRange v-else-if="look === 'daterange'" :node="node" :field="field" />
  <DateField v-else-if="DAYS.includes(field.type)" :field="field" :attrs="attrs" :model-value="value" :values="form.values" :label="field.label" @update:model-value="set($event)" />
  <span v-else-if="field.type === 'binary' || field.type === 'json'" class="muted">{{ (value ?? null) === null ? '' : `(${field.type})` }}</span>
  <input v-else-if="attrs.widget === 'password'" type="password" class="f-input" autocomplete="new-password" :value="value || ''" :placeholder="kept ? t('Kept, and never shown. Type to replace it.') : ''" @input="set($event.target.value, false)" @change="done">
  <input v-else type="text" class="f-input" :value="value ?? ''" :placeholder="placeholder" :maxlength="field.size || null" @input="set($event.target.value, false)" @change="done">
</template>
