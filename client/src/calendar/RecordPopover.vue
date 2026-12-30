<script>
// The small card beside a pressed bar: when the record is, what the view shows of it, and the ways
// on from there. The same place asks for the name of a new record after a press on an empty time.
import { computed } from 'vue'

import { saysNothing } from '../shared/format.js'
import { holds } from '../views/pyexpr.js'
import { t } from '../shared/texts.js'
import { spanText } from './timeline.js'
import { focus } from '../shared/focus.js'
import { givenForLife } from '../shared/for-life.js'
import FieldValue from '../fields/FieldValue.vue'
import PressCard from '../shared/PressCard.vue'

export default {
  name: 'RecordPopover',
  components: { FieldValue, PressCard },
  directives: { focus },
  props: { times: Object },

  setup(props, { expose }) {
    expose({})
    const { data, parts, fields, search, may, change, remove, make, makeWhole } = givenForLife(props, 'times').times
    const lines = computed(() => {
      if (!data.open) {
        return []
      }
      const { record } = data.open.event
      const values = { ...record, context: search.action.names.context, uid: search.action.names.uid }
      return parts.fields
        .filter((node) => node.attrs.name !== 'name' && !holds(node.attrs.invisible, values) && (!saysNothing(record[node.attrs.name]) || node.attrs.widget))
        .map((node) => ({ name: node.attrs.name, label: node.attrs.string || fields[node.attrs.name].label, field: fields[node.attrs.name], attrs: node.attrs }))
    })
    const close = () => {
      data.open = null
      data.making = null
    }
    const shown = computed(() => data.open || data.making)
    const title = computed(() => (data.open ? data.open.event.record.name || `#${data.open.event.id}` : t('New')))
    return { data, fields, search, may, change, remove, make, makeWhole, shown, title, lines, close, spanText, t }
  },
}
</script>

<template>
  <PressCard :at="shown && shown.at" :name="data.open ? `r${data.open.event.id}` : 'new'" :title="title" openers=".time-event" @close="close">
    <template v-if="data.open">
      <p class="muted">{{ spanText(data.open.event) }}</p>
      <slot :event="data.open.event" />
      <dl>
        <template v-for="line in lines" :key="line.name">
          <dt>{{ line.label }}</dt>
          <dd><FieldValue :field="line.field" :attrs="line.attrs" :value="data.open.event.record[line.name]" :record="data.open.event.record" :may="may.write && !line.field.readonly && line.attrs.readonly !== '1'" @edit="change(data.open.event.record, line.name, $event)" /></dd>
        </template>
      </dl>
      <div class="quick-buttons">
        <button class="btn primary" type="button" @click="search.open(data.open.event.id)">{{ t('Open') }}</button>
        <button v-if="may.unlink" class="btn" type="button" @click="remove(data.open.event)">{{ t('Delete') }}</button>
      </div>
    </template>
    <form v-else-if="data.making" @submit.prevent="make">
      <p class="muted">{{ spanText(data.making.times) }}</p>
      <input v-model="data.making.name" v-focus class="f-input" :placeholder="fields.name.label" :aria-label="fields.name.label">
      <div class="quick-buttons">
        <button class="btn primary" type="submit">{{ t('Add') }}</button>
        <button class="btn" type="button" @click="makeWhole">{{ t('More...') }}</button>
      </div>
    </form>
  </PressCard>
</template>
