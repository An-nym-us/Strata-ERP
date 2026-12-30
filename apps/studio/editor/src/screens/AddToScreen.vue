<script>
// What can be put on a screen: every field of the records that is not on it yet, and on a form a heading, a group and tabs. It is dragged to
// its place, or clicked, which puts it after what is picked.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { useSide } from '../kit/own-side.js'
import NewFilter from './NewFilter.vue'
import { fieldsOn } from './places.js'
import { groupableFields } from '@client/search/conditions.js'
import { searchParts } from '@client/views/views.js'
import { walk } from '@client/views/xml.js'

// Fields that are there for the program, not for people.
const INNER = new Set(['id', 'display_name', '__last_update'])
const KINDS = new Set(['char', 'text', 'html', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one', 'many2many', 'one2many', 'binary', 'image'])
// What the program notes about every record by itself: rarely wanted, so it is kept folded.
const KEPT = /^(create|write|activity|message|attachment)_/u
const newName = () => `studio_${Math.random().toString(36).slice(2, 10)}`

export default {
  name: 'AddToScreen',
  components: { NewFilter, PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const find = ref('')
    const fits = (field) => (screen.kind === 'search' ? field.searchable && ['char', 'text', 'html'].includes(field.type) : KINDS.has(field.type) && (screen.kind !== 'kanban' || !['one2many', 'binary', 'html'].includes(field.type)))
    // A search has filters and groupings beside its fields.
    const isMaking = ref(false)
    const addFilter = ({ label, conditions }) => {
      isMaking.value = false
      screen.add({ tag: 'filter', name: newName(), conditions }, '', null, { string: label })
    }
    const grouped = computed(() => new Set(searchParts(screen.arch, screen.fields).groups.map((group) => group.field)))
    const groupings = computed(() => (screen.kind === 'search' ? groupableFields(screen.fields).filter((field) => !INNER.has(field.name) && !grouped.value.has(field.name) && field.label.toLowerCase().includes(find.value.trim().toLowerCase())) : []))
    const groupingOf = (field) => ({ tag: 'filter', name: newName(), group_by: ['date', 'datetime'].includes(field.type) ? `${field.name}:month` : field.name })
    const fields = computed(() => {
      const there = fieldsOn(walk(screen.arch).find((node) => node.tag === 'card') || screen.arch)
      const asked = find.value.trim().toLowerCase()
      return Object.values(screen.fields)
        .filter((field) => !there.has(field.name) && !INNER.has(field.name) && fits(field) && `${field.label} ${field.name}`.toLowerCase().includes(asked))
        .sort((one, other) => one.label.localeCompare(other.label))
    })
    const lists = computed(() => [
      { title: screen.kind === 'search' ? t('Look for typed words in') : t('Fields that are not on it yet'), fields: fields.value.filter((field) => !KEPT.test(field.name)) },
      { title: t('What is kept about every record'), fields: fields.value.filter((field) => KEPT.test(field.name)), folded: !find.value },
    ])
    const take = (event, element, name) => takeUp(event, screen.dragNew(element, name))
    return { screen, find, fields, lists, isMaking, addFilter, groupings, groupingOf, PIECES: { separator: 'words', group: 'group', page: 'tab' }, take, newName, t }
  },
}
</script>

<template>
  <PanelPart v-if="screen.kind === 'form'" :title="t('Parts')">
    <div class="st-tiles"><button v-for="(icon, tag) in PIECES" :key="tag" type="button" class="st-choice" @pointerdown="take($event, {tag, name: newName()}, screen.names[tag])" @click="screen.add({tag, name: newName()})"><StudioIcon :name="icon" />{{ screen.names[tag] }}</button></div>
  </PanelPart>
  <button v-if="screen.kind === 'search'" type="button" class="st-choice" @click="isMaking = true"><StudioIcon name="plus" />{{ t('New filter...') }}</button>
  <NewFilter v-if="isMaking" @close="isMaking = false" @add="addFilter" />
  <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
  <p v-if="!fields.length && !groupings.length" class="st-hint">{{ find ? t('No field is called that.') : t('Every field is on it.') }}</p>
  <PanelPart v-for="list in lists.filter((one) => one.fields.length)" :key="list.title + list.folded" :title="list.title" :folded="list.folded">
    <button v-for="field in list.fields" :key="field.name" type="button" class="st-choice" :title="field.help || ''" @pointerdown="take($event, {tag: 'field', name: field.name}, field.label)" @click="screen.add({tag: 'field', name: field.name})"><StudioIcon name="text" />{{ field.label }}</button>
  </PanelPart>
  <PanelPart v-if="groupings.length" :title="t('Group by')">
    <button v-for="field in groupings" :key="field.name" type="button" class="st-choice" @click="screen.add(groupingOf(field), '', null, {string: field.label})"><StudioIcon name="group" />{{ field.label }}</button>
  </PanelPart>
</template>
