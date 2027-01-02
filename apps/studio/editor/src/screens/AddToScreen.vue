<script>
// What can be put on a screen: every field of the records that is not on it yet, and on a form a heading, a group, tabs, a button, the
// steps at the top and another row of them. It is dragged to its place, or clicked, which puts it after what is picked. A button asks first what it is to do, and
// the steps ask what they show.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { finds } from '../kit/finding.js'
import { foundFields, partWords } from '../kit/known-words.js'
import { useSide } from '../kit/own-side.js'
import ButtonWork from './ButtonWork.vue'
import NewFilter from './NewFilter.vue'
import SearchParts from './SearchParts.vue'
import { newName } from './changes.js'
import { isKept, pictureFor } from './fields.js'
import { fieldsOn, isSteps, parentsOf } from './places.js'
import { groupableFields } from '@client/search/conditions.js'
import { searchParts } from '@client/views/views.js'
import { walk } from '@client/views/xml.js'

// Fields that are there for the program, not for people.
const INNER = new Set(['id', 'display_name', '__last_update'])
const KINDS = new Set(['char', 'text', 'html', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one', 'many2many', 'one2many', 'binary', 'image'])
const PARTS = { separator: 'words', group: 'group', page: 'tab', button: 'button' } // what a form can be given beside fields, and its icons

export default {
  name: 'AddToScreen',
  components: { ButtonWork, NewFilter, PanelPart, SearchParts, StudioIcon },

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
    // Where the button that is asked about was let go, null while none is.
    const making = ref(null)
    const begin = (where = '', at = null) => (making.value = { where, at })
    const addButton = ({ work, label }) => {
      const { where, at } = making.value
      making.value = null
      if (screen.showCounted(work)) {
        return
      }
      const isAtBar = work.does !== 'linked' // that kind has a box of its own
      screen.add({ tag: 'button', name: newName(), ...work }, isAtBar ? where : '', isAtBar ? at : null, { string: label })
    }
    const grouped = computed(() => new Set(searchParts(screen.arch, screen.fields).groups.map((group) => group.field)))
    const groupings = computed(() => (screen.kind === 'search' ? groupableFields(screen.fields).filter((field) => !INNER.has(field.name) && !grouped.value.has(field.name) && finds(find.value, field.label)) : []))
    const groupingOf = (field) => ({ tag: 'filter', name: newName(), group_by: ['date', 'datetime'].includes(field.type) ? `${field.name}:month` : field.name })
    const fields = computed(() => {
      const there = fieldsOn(walk(screen.arch).find((node) => node.tag === 'card') || screen.arch)
      return foundFields(find.value, Object.values(screen.fields).filter((field) => !there.has(field.name) && !INNER.has(field.name) && fits(field)))
    })
    const lists = computed(() => [
      { title: screen.kind === 'search' ? t('Look for typed words in') : t('Fields that are not on it yet'), fields: fields.value.filter((field) => !isKept(field)) },
      { title: t('What is kept about every record'), fields: fields.value.filter(isKept), folded: !find.value },
    ])
    const take = (event, element, name, put) => takeUp(event, screen.dragNew(element, name, put))
    // The parts of a form that fit what is typed.
    const parts = computed(() => (screen.kind === 'form' ? Object.keys(PARTS).filter((tag) => finds(find.value, screen.names[tag], partWords()[tag])) : []))
    const takePart = (event, tag) => (tag === 'button' ? take(event, { tag }, screen.names[tag], begin) : take(event, { tag, name: newName() }, screen.names[tag]))
    const addPart = (tag) => (tag === 'button' ? begin() : screen.add({ tag, name: newName() }))
    // The steps a record goes through, for a form that has none, and a second row of them under those in the bar at the top: stages and
    // choices first, and nothing that leads to files.
    const isAsking = ref(false)
    const stepsThere = computed(() => walk(screen.arch, ['field']).filter(isSteps))
    const stepsName = computed(() => {
      const [first, ...more] = stepsThere.value
      if (screen.kind !== 'form' || more.length) {
        return ''
      }
      return first ? (parentsOf(screen.arch).get(first)?.tag === 'header' ? t('Another row of steps') : '') : t('Steps at the top')
    })
    const stepsHint = computed(() => (stepsThere.value.length ? t('They stand in a row of their own under the first, with the name of the field before them. They are only looked at: a click on one does nothing.') : t('They say how far a record is. Which steps are there? They are only looked at: a click on one does nothing.')))
    const canStep = (field) => !field.file && !isKept(field) && ((field.type === 'selection' && field.selection?.length) || (field.type === 'many2one' && field.model))
    const rank = (field) => (/stage|state|status/u.test(field.name) ? 0 : field.type === 'selection' ? 1 : 2)
    const isShownAsSteps = (field) => stepsThere.value.some((node) => node.attrs.name === field.name)
    const steps = computed(() => (stepsName.value ? Object.values(screen.fields).filter((field) => canStep(field) && !isShownAsSteps(field)).sort((one, other) => rank(one) - rank(other) || one.label.localeCompare(other.label)) : []))
    const offersSteps = computed(() => steps.value.length > 0 && finds(find.value, stepsName.value, t('status, stage, progress, state, bar')))
    const addSteps = (field) => {
      isAsking.value = false
      screen.addSteps(field.name)
    }
    return { screen, find, fields, lists, isMaking, addFilter, making, begin, addButton, groupings, groupingOf, take, parts, takePart, addPart, isAsking, steps, stepsName, stepsHint, offersSteps, addSteps, pictureFor, PARTS, t }
  },
}
</script>

<template>
  <PanelPart v-if="parts.length || offersSteps" :title="t('Parts')">
    <div class="st-tiles"><button v-for="tag in parts" :key="tag" type="button" class="st-choice" @pointerdown="takePart($event, tag)" @click="addPart(tag)"><StudioIcon :name="PARTS[tag]" />{{ screen.names[tag] }}</button>
      <button v-if="offersSteps" type="button" class="st-choice" :aria-expanded="isAsking" @click="isAsking = !isAsking"><StudioIcon name="on" />{{ stepsName }}</button></div>
    <template v-if="offersSteps && isAsking">
      <p class="st-hint">{{ stepsHint }}</p>
      <button v-for="field in steps" :key="field.name" type="button" class="st-choice" @click="addSteps(field)"><StudioIcon :name="pictureFor(field)" />{{ field.label }}</button>
    </template>
  </PanelPart>
  <ButtonWork v-if="making" @close="making = null" @done="addButton" />
  <button v-if="screen.kind === 'search'" type="button" class="st-choice" @click="isMaking = true"><StudioIcon name="plus" />{{ t('New filter...') }}</button>
  <SearchParts v-if="screen.kind === 'search'" />
  <NewFilter v-if="isMaking" :model="screen.model" @close="isMaking = false" @add="addFilter" />
  <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
  <p v-if="!fields.length && !groupings.length" class="st-hint">{{ find ? t('No field is called that.') : t('Every field is on it.') }}</p>
  <PanelPart v-for="list in lists.filter((one) => one.fields.length)" :key="list.title + list.folded" :title="list.title" :folded="list.folded">
    <button v-for="field in list.fields" :key="field.name" type="button" class="st-choice" :title="field.help || ''" @pointerdown="take($event, {tag: 'field', name: field.name}, field.label)" @click="screen.add({tag: 'field', name: field.name})"><StudioIcon :name="pictureFor(field)" />{{ field.label }}</button>
  </PanelPart>
  <PanelPart v-if="groupings.length" :title="t('Group by')">
    <button v-for="field in groupings" :key="field.name" type="button" class="st-choice" @click="screen.add(groupingOf(field), '', null, {string: field.label})"><StudioIcon name="group" />{{ field.label }}</button>
  </PanelPart>
</template>
