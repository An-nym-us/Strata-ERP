<script>
// One field of a record, to read or to type in, by the field's type. It works
// with whatever form it is inside: the record's form, or a line of a list in it.
import { computed, inject } from 'vue'

import { digitsOf, formatValue, hoursFrom, hoursText, isNumber, precisionOf } from '../shared/format.js'
import { fromBox, toBox } from '../server/moments.js'
import { session } from '../server/api.js'
import { languageName } from './letter-text.js'
import { namesIn } from '../forms/editing.js'
import { domainOf, linkOptions, placeholderField } from '../views/views.js'
import { holds, writtenDomain } from '../views/pyexpr.js'
import { state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import CountUp from '../shared/CountUp.vue'
import DocumentLook from '../documents/DocumentLook.vue'
import FieldValue from './FieldValue.vue'
import FilesField from '../files/FilesField.vue'
import JobMark from '../jobs/JobMark.vue'
import LetterText from './LetterText.vue'
import Many2manyTags from './Many2manyTags.vue'
import Many2oneField from './Many2oneField.vue'
import PictureField from '../files/PictureField.vue'
import RadioChoice from './RadioChoice.vue'
import ReferenceField from './ReferenceField.vue'
import RoleRights from '../people/RoleRights.vue'
import RolesPicker from '../people/RolesPicker.vue'
import StageBar from './StageBar.vue'
import X2manyList from './X2manyList.vue'

// Widgets drawn alike in a form, a list and on a card.
const DRAWN = ['priority', 'state_selection', 'project_task_state_selection', 'color_picker', 'kanban_color_picker', 'percentpie', 'dashboard_graph']

export default {
  name: 'FieldWidget',

  components: {
    CountUp, DocumentLook, FieldValue, FilesField, JobMark, LetterText, Many2manyTags, Many2oneField,
    PictureField, RadioChoice, ReferenceField, RoleRights, RolesPicker, StageBar,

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
    const readonly = computed(() => props.onlyRead || form.locked || field.value.readonly || holds(attrs.value.readonly, namesIn(form)))
    const required = computed(() => field.value.required || holds(attrs.value.required, namesIn(form)))
    const shown = computed(() => {
      const text = attrs.value.widget === 'float_time' ? hoursText(value.value) : formatValue(value.value, field.value, precisionOf(attrs.value))
      return field.value.type === 'boolean' ? t(text) : text
    })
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
    // The server keeps a moment in UTC; the browser's control shows and takes it on the person's clock, to the second.
    const moment = computed(() => (value.value ? toBox(value.value) : ''))
    const setMoment = (event) => set(fromBox(event.target.value))
    const showNumber = (number) => formatValue(number, field.value)
    // Beside a password stands whether one is kept, in the field its options name: it never comes to the screen itself.
    const kept = computed(() => form.values[(/'kept':\s*'(\w+)'/u.exec(attrs.value.options || '') || [])[1]])
    const within = () => writtenDomain(domainOf(attrs.value, field.value), namesIn(form))
    const link = computed(() => linkOptions(attrs.value))
    // The grey text of an empty field: what the record says in the field the view names for it, else the view's own words.
    const placeholder = computed(() => {
      const from = form.fields[placeholderField(attrs.value)]
      return (from && formatValue(form.values[from.name], from)) || attrs.value.placeholder
    })
    // The model a text for emails is used on, where the person may see such records: chosen beside the text, or in the form its line is in.
    const textOf = computed(() => {
      const place = [form, form.parent].find((one) => one && one.fields.model && one.values.model)
      return place && place.fields.model.selection.some((choice) => choice.value === place.values.model) ? place.values.model : ''
    })
    return { languageName, session, state, textOf, DRAWN, within, link, placeholder, kept, form, attrs, field, value, readonly, required, shown, showNumber, set, setNumber, setHours, hoursText, setMoment, done, moment, isNumber, digitsOf, t }
  },
}
</script>

<template>
  <span v-if="!field" class="muted">{{ attrs.name }}</span>
  <StageBar v-else-if="attrs.widget === 'statusbar' && (field.selection || field.type === 'many2one')" :field="field" :attrs="attrs" :value="value" :readonly="readonly" />
  <DocumentLook v-else-if="attrs.widget === 'document_look'" :field="field" :model-value="value" :readonly="readonly" @update:model-value="set" />
  <span v-else-if="attrs.widget === 'color' && !readonly" class="f-color"><input type="color" :value="value || '#000000'" :aria-label="field.label" @input="set($event.target.value, false)" @change="done"><span class="muted">{{ value }}</span></span>
  <PictureField v-else-if="field.file === 'image'" :class="attrs.class || null" :model-value="value" :readonly="readonly" :round="attrs.widget === 'avatar'" :label="field.label" @update:model-value="set" />
  <span v-else-if="attrs.widget === 'job_progress'" class="f-read"><JobMark :progress="value" words /></span>
  <LetterText v-else-if="attrs.widget === 'letter_text'" :model-value="value || ''" :model="textOf" :single="field.type === 'char'" :readonly="readonly" :placeholder="placeholder" :label="field.label" @update:model-value="set($event || null, false)" @done="done" />
  <div v-else-if="attrs.widget === 'letter_example'" class="letter-example"><template v-if="value"><b>{{ value.split('\n\n')[0] }}</b>{{ value.split('\n\n').slice(1).join('\n\n') }}</template><span v-else class="muted">{{ t('There is no record to show it on yet.') }}</span></div>
  <span v-else-if="attrs.widget === 'language' && !readonly" class="f-language"><input type="text" class="f-input" :value="value || ''" placeholder="fr" maxlength="12" list="languages" @input="set($event.target.value.trim() || null, false)" @change="done"><span class="muted">{{ value ? languageName(value, session.lang) || t('There is no such language.') : '' }}</span><datalist id="languages"><option v-for="one in state.languages" :key="one" :value="one">{{ languageName(one, session.lang) }}</option></datalist></span>
  <FilesField v-else-if="field.file" :model-value="field.file === 'files' ? value || [] : value ? [value] : []" :several="field.file === 'files'" :readonly="readonly" :hint="attrs.placeholder" @update:model-value="set(field.file === 'files' ? $event : $event[0] || null)" />
  <FieldValue v-else-if="DRAWN.includes(attrs.widget)" :field="field" :attrs="attrs" :value="value" :may="!readonly" @edit="set" />
  <X2manyList v-else-if="field.type === 'one2many'" :key="field.name" :node="node" :field="field" :readonly="readonly" />
  <RolesPicker v-else-if="field.type === 'many2many' && attrs.widget === 'roles'" :field="field" :model-value="value || []" :readonly="readonly" @update:model-value="set" />
  <RoleRights v-else-if="field.type === 'json' && attrs.widget === 'role_rights'" :value="value" />
  <Many2manyTags v-else-if="field.type === 'many2many'" :field="field" :model-value="value || []" :readonly="readonly" :placeholder="placeholder" :within="within" :letters="link.letters" @update:model-value="set" />
  <Many2oneField v-else-if="field.type === 'many2one'" :field="field" :link="link" :model-value="value" :readonly="readonly" :required="required" :placeholder="placeholder" :within="within" @update:model-value="set" />
  <ReferenceField v-else-if="field.type === 'reference'" :field="field" :link="link" :model-value="value" :readonly="readonly" :required="required" :placeholder="placeholder" @update:model-value="set" />
  <input v-else-if="field.type === 'boolean'" type="checkbox" class="f-check" :checked="Boolean(value)" :disabled="readonly" @change="set($event.target.checked)">
  <CountUp v-else-if="readonly && isNumber(field) && attrs.widget !== 'float_time' && typeof value === 'number'" class="f-read num" :value="value" :show="showNumber" :digits="digitsOf(field)" :arrive="!form.inLine" :place="form.inLine ? '' : `${form.model}/${form.id}/${attrs.name}`" />
  <span v-else-if="readonly && attrs.widget === 'badge'" class="f-read"><FieldValue :field="field" :attrs="attrs" :value="value" :record="form.values" /></span>
  <span v-else-if="readonly" class="f-read" :class="{num: isNumber(field), lines: field.type === 'text' && !form.inLine}">{{ shown }}</span>
  <RadioChoice v-else-if="field.type === 'selection' && attrs.widget === 'radio' && !form.inLine" :choices="field.selection" :model-value="value" :label="field.label" @update:model-value="set" />
  <select v-else-if="field.type === 'selection'" class="f-input" :value="value ?? ''" @change="set($event.target.value || null)">
    <option v-if="!required || (value ?? null) === null" value="" />
    <option v-for="choice in field.selection" :key="choice.value" :value="choice.value">{{ choice.label }}</option>
  </select>
  <textarea v-else-if="field.type === 'text' || field.type === 'html'" class="f-input" :class="{'has-more': form.inLine && (value || '').includes('\n')}" :rows="form.inLine ? 1 : 3" :value="value ?? ''" :placeholder="placeholder" @input="set($event.target.value, false)" @change="done" @blur="$event.target.scrollTop = 0" />
  <input v-else-if="attrs.widget === 'float_time'" type="text" class="f-input num" :value="hoursText(value)" placeholder="0:00" @change="setHours">
  <input v-else-if="isNumber(field)" type="number" class="f-input num" :step="field.type === 'integer' ? 1 : 'any'" :value="value ?? ''" :placeholder="placeholder" @input="setNumber" @change="done">
  <input v-else-if="field.type === 'date'" type="date" class="f-input" :value="value || ''" @change="set($event.target.value || null)">
  <input v-else-if="field.type === 'datetime'" type="datetime-local" step="1" class="f-input" :value="moment" @change="setMoment">
  <span v-else-if="field.type === 'binary' || field.type === 'json'" class="muted">{{ (value ?? null) === null ? '' : `(${field.type})` }}</span>
  <input v-else-if="attrs.widget === 'password'" type="password" class="f-input" autocomplete="new-password" :value="value || ''" :placeholder="kept ? t('Kept, and never shown. Type to replace it.') : ''" @input="set($event.target.value, false)" @change="done">
  <input v-else type="text" class="f-input" :value="value ?? ''" :placeholder="placeholder" :maxlength="field.size || null" @input="set($event.target.value, false)" @change="done">
</template>
