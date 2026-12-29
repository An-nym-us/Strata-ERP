<script>
// Gives one field the same value on every record picked in a list; the message after it takes it back.
import { computed, provide, reactive, ref } from 'vue'

import { api } from '../server/api.js'
import { putBack } from '../shared/exchange.js'
import { isMany, toServer } from '../shared/format.js'
import { formatNumber } from '../server/moments.js'
import { attempt, notify, offerUndo } from '../shared/store.js'
import { t } from '../shared/texts.js'
import DialogBox from '../shared/DialogBox.vue'
import FieldMenu from '../charts/FieldMenu.vue'
import FieldWidget from '../fields/FieldWidget.vue'

export default {
  name: 'ChangeMany',
  components: { DialogBox, FieldMenu, FieldWidget },
  props: { model: String, fields: Object, ids: Array },
  emits: ['close', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const options = computed(() => Object.values(props.fields).filter((field) => !field.readonly && !['one2many', 'binary', 'json'].includes(field.type) && field.name !== 'active').map((field) => ({ name: field.name, label: field.label })).sort((one, other) => one.label.localeCompare(other.label)))
    const name = ref('')
    const busy = ref(false)
    const form = reactive({ model: computed(() => props.model), fields: computed(() => props.fields), values: {}, id: 0, locked: false, setValue: (field, value) => (form.values[field] = value), commit: () => {} })
    provide('form', form)
    const pick = (field) => {
      name.value = field
      form.values = { [field]: isMany(props.fields[field]) ? [] : props.fields[field].type === 'boolean' ? false : null }
    }
    const node = computed(() => ({ tag: 'field', attrs: { name: name.value }, children: [] }))
    const asSentBy = (field) => (value) => (isMany(props.fields[field]) ? value || [] : toServer(value, props.fields[field]))
    const save = async () => {
      busy.value = true
      const field = name.value
      const asSent = asSentBy(field)
      const done = await attempt(async () => {
        // asked once: what to put back if the change is undone
        const before = new Map((await api.model(props.model, 'read', { ids: props.ids, fields: [field] })).records.map((record) => [record.id, asSent(record[field])]))
        const given = asSent(form.values[field])
        await api.model(props.model, 'write', { ids: props.ids, values: { [field]: given } })
        offerUndo(t('{0} record(s) changed', formatNumber(before.size)), async () => {
          const failed = await putBack(props.model, field, before, given, asSent)
          emit('done')
          if (failed) {
            notify(t('{0} record(s) were left as they are: changed since, or not yours to change back.', formatNumber(failed)))
          }
        })
        return true
      })
      busy.value = false
      if (done) {
        emit('done')
        emit('close')
      }
    }
    const chosen = computed(() => [name.value])
    return { options, chosen, name, busy, pick, node, save, formatNumber, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Change {0} record(s)', formatNumber(ids.length))" :busy="busy" @close="$emit('close')">
    <div class="change-line">
      <FieldMenu :options="options" :chosen="chosen" @pick="pick">{{ name ? fields[name].label : t('Choose a field') }} ▾</FieldMenu>
      <span v-if="name" class="import-arrow" aria-hidden="true">→</span>
      <div v-if="name" :key="name" class="change-value"><FieldWidget :node="node" /></div>
    </div>
    <template #foot>
      <span class="grow" />
      <button class="btn quiet" type="button" :disabled="busy" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button class="btn primary" type="button" :disabled="busy || !name" @click="save">{{ t('Change them') }}</button>
    </template>
  </DialogBox>
</template>
