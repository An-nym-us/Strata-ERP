<script>
// The box a comment or a note is written in, or changed in afterwards. "@" offers the people who
// may open the record. Ctrl+Enter sends. What is typed is the parent's to keep (`modelValue`), and what stands below it
// (the slot: receivers, files), as well as whom it names (`people`, each new one told by `mention`); `filled` says that there is something to send without a text.
import { nextTick, onMounted, ref } from 'vue'

import { mentionAt, namedIn, withMention } from './chatter.js'
import { t } from '../shared/texts.js'
import PeopleBox from './PeopleBox.vue'

export default {
  name: 'ChatterWriter',
  components: { PeopleBox },
  props: { model: String, id: Number, modelValue: String, people: { type: Array, default: () => [] }, hint: String, label: String, busy: Boolean, focused: Boolean, cancels: Boolean, filled: Boolean, attaches: Boolean },
  emits: ['update:modelValue', 'mention', 'send', 'cancel', 'attach'],

  setup(props, { emit, expose }) {
    expose({})
    const box = ref(null)
    const at = ref(null) // the name being typed
    const fit = () => {
      box.value.style.height = 'auto'
      box.value.style.height = `${box.value.scrollHeight + 2}px`
    }
    const look = () => (at.value = mentionAt(box.value.value, box.value.selectionStart))
    const typing = () => {
      emit('update:modelValue', box.value.value)
      look()
      fit()
    }
    const pick = async (one) => {
      const { text, caret } = withMention(props.modelValue, at.value, one.name)
      emit('mention', one)
      at.value = null
      emit('update:modelValue', text)
      await nextTick()
      box.value.focus()
      box.value.setSelectionRange(caret, caret)
      fit()
    }
    const send = async () => {
      if ((props.modelValue.trim() || props.filled) && !props.busy) {
        emit('send', { text: props.modelValue, people: namedIn(props.modelValue, props.people) })
        await nextTick()
        fit()
      }
    }
    onMounted(() => {
      fit()
      if (props.focused) {
        box.value.focus()
        box.value.setSelectionRange(props.modelValue.length, props.modelValue.length)
      }
    })
    // The keys of the box itself, once the list of names had no use for them.
    const press = (event) => {
      if (event.key === 'Enter' && (event.ctrlKey || event.metaKey)) {
        event.preventDefault()
        send()
      } else if (event.key === 'Escape') {
        emit('cancel')
      }
    }
    return { box, at, look, typing, pick, send, press, t }
  },
}
</script>

<template>
  <PeopleBox :id="id" class="writer" :model="model" :typed="at ? at.typed : null" @pick="pick">
    <template #default="{keys}">
      <textarea
        ref="box" class="f-input writer-text" rows="1" :value="modelValue" :placeholder="hint" :aria-label="hint" @input="typing" @click="look" @blur="at = null"
        @keydown="keys($event) || press($event)"
      />
      <slot />
      <div v-if="modelValue.trim() || filled || cancels" class="writer-foot">
        <button v-if="attaches" class="btn quiet writer-attach" type="button" :title="t('Add files')" :aria-label="t('Add files')" @click="$emit('attach')"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M13 7.500 7.800 12.700a3.200 3.200 0 0 1-4.500-4.500l5.600-5.600a2.100 2.100 0 0 1 3 3L6.500 11a1 1 0 0 1-1.500-1.500l4.700-4.700" /></svg></button>
        <span class="muted writer-hint">{{ t('@ names somebody, Ctrl+Enter sends') }}</span>
        <button v-if="cancels" class="btn quiet" type="button" @click="$emit('cancel')">{{ t('Discard') }}</button>
        <button class="btn primary" type="button" :disabled="busy || !(modelValue.trim() || filled)" @click="send">{{ label }}</button>
      </div>
    </template>
  </PeopleBox>
</template>
