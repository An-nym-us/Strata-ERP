<script>
// One element of a board's card, and through itself everything inside it: fields drawn by their
// widgets, labels before them, plain HTML, and a condition (invisible="..."), which is Python over the
// record's values. No text of a record is ever read as HTML.
import { computed, inject } from 'vue'

import { labelOf } from '../forms/labels.js'
import { partFor } from '../shared/own-parts.js'
import { holds } from '../views/pyexpr.js'
import FieldValue from '../fields/FieldValue.vue'
import StatIcon from '../forms/StatIcon.vue'

const HTML = new Set(['div', 'span', 'p', 'h1', 'h2', 'h3', 'h4', 'b', 'i', 'u', 'strong', 'em', 'small', 'ul', 'ol', 'li', 'hr', 'br', 'footer', 'aside', 'main', 'header'])

export default {
  name: 'KanbanNode',
  components: { FieldValue, StatIcon },
  props: { node: Object, record: Object },

  setup(props, { expose }) {
    expose({})
    const board = inject('board')
    const InsideNode = partFor('KanbanNode', 'kanban-node') // what draws the elements in this one
    const attrs = computed(() => props.node.attrs || {})
    const values = computed(() => ({ ...props.record, context: board.names.context, uid: board.names.uid }))
    const hidden = computed(() => Boolean(props.node.tag) && holds(attrs.value.invisible, values.value))
    const field = computed(() => (props.node.tag === 'field' ? board.fields[attrs.value.name] : null))
    const isEmpty = (name) => {
      const value = props.record[name]
      return value === null || value === undefined || value === '' || (Array.isArray(value) && !value.length)
    }
    const empty = computed(() => isEmpty(attrs.value.name))
    // The words of a <label>, as on a form; none for a field without a value, of which the card shows nothing either.
    const label = computed(() => (props.node.tag !== 'label' || (attrs.value.for && isEmpty(attrs.value.for)) ? '' : labelOf(props.node, board.fields).text))
    // A button that is a picture alone has its tip (help="...") as its name for a screen reader.
    const tip = computed(() => {
      const { help, string } = attrs.value
      const wordless = !string && !(props.node.children || []).some((child) => child.tag || child.text.trim())
      return help ? { title: help, ...(wordless ? { 'aria-label': help } : {}) } : {}
    })
    return { board, InsideNode, attrs, hidden, field, empty, label, tip, HTML }
  },
}
</script>

<template>
  <template v-if="!node.tag">{{ node.text }}</template>
  <template v-else-if="hidden" />
  <template v-else-if="node.tag === 'field'">
    <span v-if="field && (!empty || attrs.widget && (!field.file || attrs.widget === 'avatar'))" class="k-field" :class="[attrs.class || null, {cover: attrs.widget === 'attachment_image'}]"><FieldValue :field="field" :attrs="attrs" :value="record[attrs.name]" :record="record" :may="board.may.write && !field.readonly" @edit="board.change(record, attrs.name, $event)" /></span>
  </template>
  <template v-else-if="node.tag === 'label' && (attrs.for || attrs.string)"><span v-if="label" class="k-label">{{ label }}</span></template>
  <button v-else-if="node.tag === 'a' || node.tag === 'button'" v-bind="tip" class="k-link" type="button" @click.stop="board.press(record, attrs)"><StatIcon v-if="attrs.icon" :node="node" /><template v-if="attrs.string">{{ attrs.string }}</template><component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" :record="record" /></button>
  <component :is="node.tag" v-else-if="HTML.has(node.tag)" :class="attrs.class || null"><component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" :record="record" /></component>
  <template v-else><component :is="InsideNode" v-for="(child, at) in node.children || []" :key="at" :node="child" :record="record" /></template>
</template>
