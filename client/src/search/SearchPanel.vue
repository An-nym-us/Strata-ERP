<script>
// What the search field's arrow opens: the filters, the ways to group and the kept searches, beside each other on a
// computer, one under the other in a sheet on a phone. The arrow keys walk it, Escape closes it.
import { computed, ref, watch } from 'vue'

import { partName, partsOf } from '../charts/measures.js'
import { device } from '../shared/device.js'
import { attempt, state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { groupableFields } from './conditions.js'
import { dateOptions, reachOf } from './dates.js'
import { forgetSearch, keepSearch, loadSaved } from './saved.js'
import { theSearch } from './search.js'
import { focus } from '../shared/focus.js'
import FacetIcon from './FacetIcon.vue'
import MenuDrop from '../shared/MenuDrop.vue'
import SavedSearch from './SavedSearch.vue'

const NO_GROUPS = ['calendar', 'activity'] // the views that draw no groups

export default {
  name: 'SearchPanel',
  components: { FacetIcon, MenuDrop, SavedSearch },
  directives: { focus },
  props: { sorts: { type: Array, default: () => [] } },
  emits: ['filter'],

  setup(props, { emit, expose }) {
    expose({})
    const search = theSearch()
    const { parts, fields, typed, view, action, toggleFilter, toggleDate, compareWith, toggleGroup, isUsed } = search
    const model = action.res_model
    const opened = ref('') // the date whose months or steps are shown
    const open = (name) => (opened.value = opened.value === name ? '' : name)

    // The filters, one list for each set, then those by a date.
    const sets = computed(() => {
      const found = new Map()
      parts.filters.forEach((filter) => found.set(filter.set, [...(found.get(filter.set) || []), filter]))
      return [...found.values()]
    })
    const dates = computed(() => (typed.panel ? parts.dates.map((filter) => ({ ...filter, options: dateOptions(reachOf(filter.attrs)), chosen: search.chosenOf(filter.name) })) : []))
    const compares = computed(() => (search.canCompare && search.dateFilters.value.length ? [{ name: 'previous', label: t('Previous period') }, { name: 'year', label: t('Previous year') }] : []))

    // The ways to group: the view's own, and those of a field the person added. A date opens into its steps.
    const grouped = computed(() => search.groupings.value)
    const isOn = (group, by = null) => grouped.value.some((one) => one.field === group.field && (by === null || one.by === by))
    const ways = computed(() => {
      const added = grouped.value.filter((one, at) => !parts.groups.some((group) => group.field === one.field) && grouped.value.findIndex((other) => other.field === one.field) === at)
      return [...parts.groups, ...added.map((one) => ({ name: one.name, label: fields[one.field].label, field: one.field }))].map((group) => ({ ...group, steps: partsOf(fields[group.field]) }))
    })
    const more = computed(() => groupableFields(fields).filter((field) => !ways.value.some((group) => group.field === field.name)))
    const addGroup = (event) => {
      const name = event.target.value
      event.target.value = ''
      if (name) {
        search.toggleGroup(name)
      }
    }

    // The searches kept, asked for again when the panel opens; `naming` is the one being kept: { name, first, everyone }.
    const saved = computed(() => state.searches[model] || null)
    const own = computed(() => (saved.value || []).filter((one) => one.own))
    const shared = computed(() => (saved.value || []).filter((one) => !one.own))
    const naming = ref(null)
    const changing = ref(null) // the kept search whose settings are open
    watch(
      () => typed.panel,
      (now) => {
        naming.value = null
        opened.value = ''
        if (now) {
          loadSaved(model)
        }
      },
    )
    const startNaming = () => (naming.value = { name: '', first: false, everyone: false })
    const keepIt = async () => {
      const asked = naming.value
      const name = asked ? asked.name.trim() : ''
      if (!name) {
        return
      }
      naming.value = null // at once: Enter pressed twice keeps one search
      if ((await attempt(() => keepSearch(model, search.toKeep(), { ...asked, name, action: action.id }))) !== undefined) {
        loadSaved(model)
      } else if (typed.panel) {
        naming.value ??= asked
      }
    }
    const forgetIt = async (one) => {
      if ((await sure(t('Delete the saved search {0}?', one.name), t('Delete'), true)) && (await attempt(() => forgetSearch(one.id))) !== undefined) {
        loadSaved(model)
      }
    }
    const change = (one) => {
      typed.panel = false
      changing.value = one
    }
    const changed = () => {
      changing.value = null
      loadSaved(model)
    }
    const use = (one) => {
      typed.panel = false
      search.useSaved(one)
    }

    // The arrow keys: up and down in a column, sideways to the next one.
    function walk(event) {
      const by = { ArrowDown: 1, ArrowUp: -1, ArrowRight: 1, ArrowLeft: -1, Home: 0, End: 0 }[event.key]
      if (by === undefined || /^(INPUT|SELECT)$/u.test(event.target.tagName)) {
        return
      }
      event.preventDefault()
      const placesIn = (column) => [...column.querySelectorAll('.sp-item:not([disabled]), .sp-custom-group')]
      const column = event.target.closest('.sp-col')
      const columns = [...event.currentTarget.querySelectorAll('.sp-col')].filter((one) => placesIn(one).length)
      const at = placesIn(column).indexOf(event.target.closest('.sp-saved') ? event.target.closest('.sp-saved').querySelector('.sp-item') : event.target)
      const sideways = event.key === 'ArrowRight' || event.key === 'ArrowLeft'
      const into = placesIn(sideways ? columns[(columns.indexOf(column) + by + columns.length) % columns.length] : column)
      const to = event.key === 'Home' ? 0 : event.key === 'End' ? into.length - 1 : sideways ? Math.min(at, into.length - 1) : (at + by + into.length) % into.length
      into[to].focus()
    }
    const close = () => {
      typed.panel = false
      document.querySelector('.searchbox .search')?.focus()
    }
    return {
      typed, view, action, toggleFilter, toggleDate, compareWith, toggleGroup, isUsed, device, opened, open, sets, dates, compares, ways, more, isOn, addGroup, partName,
      groups: !NO_GROUPS.includes(search.kind), saved, own, shared, naming, startNaming, keepIt, forgetIt, changing, change, changed, use, walk, close, t,
      custom: () => emit('filter'),
    }
  },
}
</script>

<template>
  <MenuDrop :open="typed.panel" :title="t('Filters')" look="search-panel" @close="typed.panel = false" @keydown="walk" @keydown.esc.stop="close">
    <div class="sp-col sp-filters">
      <div class="sp-title"><FacetIcon kind="filter" />{{ t('Filters') }}</div>
      <div v-for="(set, at) in sets" :key="at" class="sp-set" role="group">
        <button v-for="filter in set" :key="filter.name" class="sp-item" :class="{on: view.filters.includes(filter.name)}" type="button" role="menuitemcheckbox" :aria-checked="view.filters.includes(filter.name)" @click="toggleFilter(filter.name)">{{ filter.label }}</button>
      </div>
      <div v-if="dates.length" class="sp-set" role="group">
        <template v-for="filter in dates" :key="filter.name">
          <button class="sp-item sp-opens" :class="{on: filter.chosen.length}" type="button" role="menuitem" :aria-expanded="opened === filter.name" @click="open(filter.name)">{{ filter.label }}<span class="field-more" :class="{open: opened === filter.name}" aria-hidden="true">›</span></button>
          <div v-if="opened === filter.name" class="sp-steps">
            <div v-for="(options, index) in filter.options" :key="index" class="sp-set" role="group">
              <button v-for="option in options" :key="option.name" class="sp-item" :class="{on: filter.chosen.includes(option.name)}" type="button" role="menuitemcheckbox" :aria-checked="filter.chosen.includes(option.name)" @click="toggleDate(filter.name, option.name)">{{ option.label }}</button>
            </div>
          </div>
        </template>
      </div>
      <div v-if="compares.length" class="sp-set" role="group" :aria-label="t('Comparison')">
        <div class="sp-title">{{ t('Comparison') }}</div>
        <button v-for="one in compares" :key="one.name" class="sp-compare sp-item" :class="{on: view.compare === one.name}" type="button" role="menuitemcheckbox" :aria-checked="view.compare === one.name" @click="compareWith(one.name)">{{ one.label }}</button>
      </div>
      <button class="sp-add sp-item" type="button" role="menuitem" @click="custom">{{ t('Add Custom Filter') }}</button>
    </div>
    <div v-if="device.phone && sorts.length" class="sp-col">
      <div class="sp-title">{{ t('Sort') }}</div>
      <button v-for="one in sorts" :key="one.name" class="sp-item" :class="{on: one.mark}" type="button" @click="one.run()">{{ one.label }}{{ one.mark }}</button>
    </div>
    <div v-if="groups && (ways.length || more.length)" class="sp-col sp-groups">
      <div class="sp-title"><FacetIcon kind="group" />{{ t('Group By') }}</div>
      <template v-for="group in ways" :key="group.name">
        <template v-if="group.steps.length">
          <button class="sp-item sp-opens" :class="{on: isOn(group)}" type="button" role="menuitem" :aria-expanded="opened === `${group.name}/by`" @click="open(`${group.name}/by`)">{{ group.label }}<span class="field-more" :class="{open: opened === `${group.name}/by`}" aria-hidden="true">›</span></button>
          <div v-if="opened === `${group.name}/by`" class="sp-steps" role="group">
            <button v-for="by in group.steps" :key="by" class="sp-item" :class="{on: isOn(group, by)}" type="button" role="menuitemcheckbox" :aria-checked="isOn(group, by)" @click="toggleGroup(`${group.name}:${by}`)">{{ partName(by) }}</button>
          </div>
        </template>
        <button v-else class="sp-item" :class="{on: isOn(group)}" type="button" role="menuitemcheckbox" :aria-checked="isOn(group)" @click="toggleGroup(group.name)">{{ group.label }}</button>
      </template>
      <select v-if="more.length" class="f-input sp-custom-group" value="" :aria-label="t('Add Custom Group')" @change="addGroup">
        <option value="">{{ t('Add Custom Group') }}</option>
        <option v-for="field in more" :key="field.name" :value="`field:${field.name}`">{{ field.label }}</option>
      </select>
    </div>
    <div v-if="saved" class="sp-col sp-favorites">
      <div class="sp-title"><FacetIcon kind="star" />{{ t('Favorites') }}</div>
      <div v-for="(list, index) in [own, shared]" :key="index" class="sp-set" role="group" :aria-label="index ? t('Shared with you') : t('Your own')">
        <div v-for="one in list" :key="one.id" class="sp-saved">
          <button class="sp-item" :class="{on: isUsed(one), broken: one.broken}" type="button" role="menuitemcheckbox" :aria-checked="isUsed(one)" :disabled="one.broken" :title="one.broken ? t('It looks at something that is not there any more.') : one.first ? t('This screen starts with it') : ''" @click="use(one)">{{ one.name }}</button>
          <template v-if="one.own"><button v-if="!one.broken" class="sp-share" type="button" :title="t('Change or share')" :aria-label="t('Change or share {0}', one.name)" @click="change(one)">✎</button><button class="tag-x" type="button" :aria-label="t('Delete {0}', one.name)" @click="forgetIt(one)">×</button></template>
        </div>
      </div>
      <form v-if="naming" class="sp-name" @submit.prevent="keepIt">
        <input v-model="naming.name" v-focus class="f-input" maxlength="200" :aria-label="t('Name')" :placeholder="t('Name')">
        <label><input v-model="naming.first" type="checkbox"> {{ t('Start with it') }}</label>
        <label><input v-model="naming.everyone" type="checkbox"> {{ t('Share with my company') }}</label>
        <button class="btn primary" type="submit" :disabled="!naming.name.trim()">{{ t('Save') }}</button>
      </form>
      <button v-else class="sp-add sp-item sp-save" type="button" role="menuitem" @click="startNaming">{{ t('Save current search') }}</button>
    </div>
  </MenuDrop>
  <SavedSearch v-if="changing" :saved="changing" :action="action.id" @close="changing = null" @saved="changed" />
</template>
