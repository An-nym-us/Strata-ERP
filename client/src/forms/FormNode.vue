<script>
// One element of a form view, and through itself everything inside it:
// <form> <header> <sheet> <group> <notebook> <page> <field> <button>
// <separator> <label> <chatter>, and plain HTML an app wrote into its view. Inside a <button> a field is only shown. The buttons
// of the form's button box stand above the form (SmartButtons.vue), and not here.
import { computed, inject } from 'vue'

import { device } from '../shared/device.js'
import { isNumber } from '../shared/format.js'
import { saidTone } from '../shared/states.js'
import { holds } from '../views/pyexpr.js'
import ChatterPanel from '../chatter/ChatterPanel.vue'
import { partFor } from '../shared/own-parts.js'
import { canPress } from './buttons.js'
import { labelFieldOf, labelOf } from './labels.js'
import { notebookKey, pageKey } from './lines.js'
import FieldCard from '../debug/FieldCard.vue'
import FieldValue from '../fields/FieldValue.vue'
import FieldWidget from '../fields/FieldWidget.vue'
import RibbonMark from './RibbonMark.vue'

const HTML = new Set(['div', 'span', 'p', 'h1', 'h2', 'h3', 'h4', 'b', 'i', 'u', 'strong', 'em', 'small', 'ul', 'ol', 'li', 'hr', 'br'])
// <widget name="..."/>: a part of a form that is no field, by the component that draws it. One more, web_ribbon, takes its words
// from the view.
const WIDGETS = { user_access: 'user-access' }

export default {
  name: 'FormNode',
  components: { FieldCard, FieldValue, FieldWidget, RibbonMark },
  props: { node: Object, inGroup: Boolean, inButton: Boolean },

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const InsideNode = partFor('FormNode', 'form-node') // what draws the elements in this one
    const Chatter = partFor('ChatterPanel', ChatterPanel)
    const node = computed(() => props.node)
    const attrs = computed(() => props.node.attrs || {})
    const hidden = computed(() => Boolean(node.value.tag) && (Boolean(form.lifted?.has(node.value)) || holds(attrs.value.invisible, form.values)))
    const field = computed(() => (node.value.tag === 'field' ? form.fields[attrs.value.name] : null))
    const required = computed(
      () => Boolean(field.value) && !field.value.readonly && !holds(attrs.value.readonly, form.values) && (field.value.required || holds(attrs.value.required, form.values)),
    )
    // A group of groups lays them side by side; a group of fields is a column of label and value.
    const outer = computed(() => node.value.tag === 'group' && node.value.children.some((child) => child.tag === 'group'))
    const wide = computed(() => !props.inGroup || attrs.value.nolabel === '1' || (field.value && field.value.type === 'one2many'))
    // Words that stand by themselves and that the view gives a tone are a message to whoever reads the form, in a frame of that tone.
    const banner = computed(() => {
      const tone = wide.value && ['text', 'char'].includes(field.value?.type) && attrs.value.nolabel === '1' && form.values[attrs.value.name] ? saidTone(attrs.value, form.values) : null
      return tone ? ['banner', tone] : null
    })
    const pages = computed(() => (node.value.tag === 'notebook' ? node.value.children.filter((child) => child.tag === 'page' && !holds(child.attrs.invisible, form.values)) : []))
    const tabKey = computed(() => (node.value.tag === 'notebook' ? notebookKey(node.value) : ''))
    const page = computed(() => pages.value.find((candidate) => pageKey(candidate) === form.tabs[tabKey.value]) || pages.value[0] || null)
    const showPage = (candidate) => (form.tabs[tabKey.value] = pageKey(candidate))
    const labelFor = computed(() => (node.value.tag === 'label' ? labelOf(node.value, form.fields, form.arch) : null))
    const labelTarget = computed(() => (node.value.tag === 'label' ? labelFieldOf(node.value, form.fields, form.arch) : { field: null, attrs: {} }))
    const style = computed(() => {
      const classes = (attrs.value.class || '').split(' ')
      return { primary: classes.includes('btn-primary') || classes.includes('oe_highlight'), stat: classes.includes('oe_stat_button') }
    })
    // What a button says: its words and what stands inside it; its method's name only where it has neither.
    const words = computed(() => attrs.value.string || (node.value.children && node.value.children.length ? '' : attrs.value.name))
    // On a phone the header's buttons stand in the bar at the bottom (FormView.vue); what else it holds stays here.
    const inHeader = computed(() => (node.value.children || []).filter((child) => child.tag && !(device.phone && !form.inWindow && child.tag === 'button')))
    return { form, InsideNode, Chatter, attrs, inHeader, hidden, field, required, outer, wide, banner, pages, page, pageKey, showPage, labelFor, labelTarget, style, words, canPress, isNumber, HTML, WIDGETS }
  },
}
</script>

<template>
  <template v-if="!node.tag">{{ node.text }}</template>
  <template v-else-if="hidden" />
  <component :is="Chatter" v-else-if="node.tag === 'chatter'" />
  <template v-else-if="node.tag === 'footer' && form.inWindow" />
  <div v-else-if="node.tag === 'form'" class="f-form" :class="{'with-chatter': node.children.some((child) => child.tag === 'chatter')}">
    <component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" />
  </div>
  <div v-else-if="node.tag === 'header' && inHeader.length" class="f-header">
    <component :is="InsideNode" v-for="child in inHeader" :key="node.children.indexOf(child)" :node="child" />
  </div>
  <template v-else-if="node.tag === 'header'" />
  <div v-else-if="node.tag === 'sheet'" class="f-sheet">
    <component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" />
  </div>
  <div v-else-if="node.tag === 'group' && outer" class="g-outer">
    <div v-if="attrs.string" class="g-title">{{ attrs.string }}</div>
    <component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" :in-group="child.tag !== 'group'" />
  </div>
  <div v-else-if="node.tag === 'group'" class="g-leaf">
    <div v-if="attrs.string" class="g-title">{{ attrs.string }}</div>
    <component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" in-group />
  </div>
  <div v-else-if="node.tag === 'notebook'" class="f-notebook">
    <div class="tabs" role="tablist">
      <button v-for="candidate in pages" :key="pageKey(candidate)" class="tab" type="button" :class="{on: candidate === page}" role="tab" @click="showPage(candidate)">{{ candidate.attrs.string || candidate.attrs.name }}</button>
    </div>
    <div v-if="page" :key="pageKey(page)" class="tab-page">
      <component :is="InsideNode" v-for="(child, at) in page.children" :key="pageKey(page) + at" :node="child" />
    </div>
  </div>
  <template v-else-if="node.tag === 'field'">
    <template v-if="!field" />
    <span v-else-if="inButton" class="stat-part">
      <FieldWidget v-if="isNumber(field)" :node="node" only-read />
      <span v-else class="f-read"><FieldValue :field="field" :attrs="attrs" :value="form.values[attrs.name]" :record="form.values" /></span>
      <span v-if="attrs.widget === 'statinfo' && attrs.nolabel !== '1'" class="stat-label">{{ attrs.string || field.label }}</span>
    </span>
    <div v-else-if="wide" class="f-wide" :class="banner" :role="banner ? 'status' : null"><FieldWidget :node="node" /></div>
    <template v-else>
      <FieldCard tag="label" class="f-label" :class="{required}" :field="field" :attrs="attrs" :model="form.model" :help="attrs.help || field.help || ''">{{ attrs.string || field.label }}</FieldCard>
      <div class="f-value"><FieldWidget :node="node" /></div>
    </template>
  </template>
  <button v-else-if="node.tag === 'button'" class="btn" type="button" :class="style" :disabled="form.busy || !canPress(node)" :title="attrs.help || null" @click="form.press(node)"><template v-if="words">{{ words }}</template><component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" in-button /></button>
  <div v-else-if="node.tag === 'separator'" class="f-separator">{{ attrs.string }}</div>
  <RibbonMark v-else-if="node.tag === 'widget' && attrs.name === 'web_ribbon'" :title="attrs.title" :colour="attrs.bg_color" />
  <component :is="WIDGETS[attrs.name]" v-else-if="node.tag === 'widget' && WIDGETS[attrs.name]" />
  <FieldCard v-else-if="node.tag === 'label' && labelTarget.field" tag="label" class="f-label" :class="{required: labelFor.required}" :field="labelTarget.field" :attrs="labelTarget.attrs" :model="form.model" :help="labelFor.help || ''">{{ labelFor.text }}</FieldCard>
  <label v-else-if="node.tag === 'label'" class="f-label" :class="{required: labelFor.required}" :title="labelFor.help">{{ labelFor.text }}</label>
  <component :is="node.tag" v-else-if="HTML.has(node.tag)" :class="attrs.class || null">
    <component :is="InsideNode" v-for="(child, at) in node.children" :key="at" :node="child" :in-button="inButton" />
  </component>
  <template v-else>
    <component :is="InsideNode" v-for="(child, at) in node.children || []" :key="at" :node="child" :in-group="inGroup" :in-button="inButton" />
  </template>
</template>
