<script>
// The search field over every view: what is searched for as chips in it, the words typed, the lines they could stand for
// ("Customer: acme", a record of that name), and behind its arrow the filters, groupings and kept searches (SearchPanel.vue).
// All of it works from the keyboard: the arrows walk the lines, the chips and the panel, Enter takes, Backspace takes away.
import { computed, nextTick, reactive, ref, useId, watch } from 'vue'

import { api } from '../server/api.js'
import { fieldsOf } from '../shared/exchange.js'
import { device } from '../shared/device.js'
import { attempt, nameOf, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { debugMode } from '../debug/debug-mode.js'
import { rulesFrom, searchableFields } from './conditions.js'
import { shownWord, suggestionsFor } from './offers.js'
import { theSearch } from './search.js'
import CustomFilter from './CustomFilter.vue'
import FacetIcon from './FacetIcon.vue'
import SearchPanel from './SearchPanel.vue'

const RECORDS = 8 // of a link, shown under its line

export default {
  name: 'SearchBox',
  components: { CustomFilter, FacetIcon, SearchPanel },
  props: { sorts: Array },

  setup(_props, { expose }) {
    expose({})
    const search = theSearch()
    const { action, parts, fields, typed, typing, facets } = search
    const root = ref(null)
    const listId = useId()
    const input = () => root.value && root.value.querySelector('.search')
    const chips = () => [...root.value.querySelectorAll('.facet')]

    // ---- the lines under what is typed --------------------------------------------------------
    const look = reactive({ at: 0, open: '', records: [], asked: 0, shut: false })
    const lines = computed(() =>
      suggestionsFor(parts, look.shut ? '' : typed.text).flatMap((one) => {
        if (one.key !== look.open || !one.model) {
          return [one]
        }
        const found = look.records.map(([id, name]) => ({ key: `${one.key}/${id}`, label: '', shown: name, deep: true, word: { f: one.word.f, id, l: name } }))
        return [one, ...(found.length ? found : [{ key: `${one.key}/none`, label: '', shown: t('Nothing found'), deep: true, word: null }])]
      }),
    )
    watch(
      () => typed.text,
      () => Object.assign(look, { at: 0, open: '', records: [], shut: false }),
    )
    // Opens a link's line on the records of that name, or closes it.
    async function openLine(line) {
      if (look.open === line.key) {
        look.open = ''
        return
      }
      look.asked += 1
      const mine = look.asked
      const got = await attempt(() => api.model(line.model, 'name_search', { name: typed.text.trim(), limit: RECORDS, domain: [] }))
      if (mine === look.asked && got) {
        Object.assign(look, { open: line.key, records: got.result })
      }
    }
    const take = (line) => {
      if (line && line.word) {
        search.addWord(line.word)
        input()?.focus()
      }
    }
    const step = (by) => (look.at = (look.at + by + lines.value.length) % lines.value.length)

    // ---- the custom filter -------------------------------------------------------------------------
    const editing = ref(null) // { group, domain, instead } while its dialog is open
    const newFilter = () => {
      typed.panel = false
      editing.value = { group: null, domain: null, instead: null }
    }
    // A chip pressed: its conditions as rules to change, which then stand in its place.
    async function edit(facet) {
      if (!facet.domain) {
        return
      }
      const all = await attempt(() => fieldsOf(action.res_model))
      const group = all && (await rulesFrom(facet.domain, searchableFields(all), fieldsOf))
      if (group || (all && debugMode.on)) {
        editing.value = { group, domain: facet.domain, instead: facet.take }
      } else if (all) {
        notify(t('These conditions say more than rules can show.'), 'warning')
      }
    }
    const added = (filter) => {
      const { instead } = editing.value
      editing.value = null
      search.addCustom(filter, instead)
    }

    // ---- the keys -----------------------------------------------------------------------------
    async function openPanel() {
      typed.panel = true
      await nextTick()
      root.value.querySelector('.search-panel .sp-item')?.focus()
    }
    const closePanel = () => {
      typed.panel = false
      input()?.focus()
    }
    const focusChip = (at) => (chips()[at] || input())?.focus()
    // The arrows sideways open and close a link's line; from the start of an empty field they go to the chips.
    function sideways(event) {
      const line = lines.value[look.at]
      const opens = event.key === 'ArrowRight'
      if (line && line.model && opens !== (look.open === line.key) && (!opens || event.target.selectionStart === typed.text.length)) {
        event.preventDefault()
        openLine(line)
      } else if (!opens && !typed.text && facets.value.length) {
        event.preventDefault()
        focusChip(facets.value.length - 1)
      }
    }
    // Away with the lines; and once the records are narrowed by what is typed, away with that, so that the field never says other than they do.
    const escape = () => {
      if (typed.panel) {
        closePanel()
      } else if (lines.value.length && !typing.words().length) {
        look.shut = true
        typing.hold()
      } else {
        typed.text = ''
      }
    }
    const keys = {
      ArrowDown: () => (lines.value.length ? step(1) : openPanel()),
      ArrowUp: () => lines.value.length && step(-1),
      Enter: () => (lines.value.length ? take(lines.value[look.at]) : typed.text.trim() ? (look.shut = false) : search.reload()),
      Escape: escape,
    }
    function pressed(event) {
      if (event.isComposing) {
        return // a sign that is still being put together, as in Japanese
      }
      if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') {
        sideways(event)
      } else if (event.key === 'Backspace' && !typed.text && facets.value.length) {
        facets.value[facets.value.length - 1].drop()
      } else if (keys[event.key]) {
        event.preventDefault()
        keys[event.key]()
      }
    }
    async function pressedChip(event, facet, at) {
      if (event.target !== event.currentTarget) {
        return // its cross
      }
      if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') {
        event.preventDefault()
        focusChip(event.key === 'ArrowLeft' ? Math.max(0, at - 1) : at + 1)
      } else if (event.key === 'Backspace' || event.key === 'Delete') {
        event.preventDefault()
        facet.drop()
        await nextTick()
        focusChip(at - 1)
      } else if (event.key === 'Enter') {
        edit(facet)
      }
    }

    const between = (facet) => (facet.kind === 'group' ? ' › ' : ` ${t('or')} `)
    const wordsOf = (facet) => facet.words.map((one) => (typeof one === 'string' ? one : shownWord(one, fields, nameOf))).join(between(facet))
    const canType = parts.textFields.length > 0 || parts.fields.length > 0
    return { action, typed, facets, root, listId, lines, look, take, openLine, pressed, pressedChip, openPanel, editing, newFilter, edit, added, wordsOf, canType, device, t }
  },
}
</script>

<template>
  <div ref="root" class="cp-search">
    <div class="searchbox" @click.self="root.querySelector('.search').focus()">
      <span v-if="facets.length" class="facets" role="list" :aria-label="t('What is searched for')">
        <span v-for="(facet, at) in facets" :key="facet.key" class="facet" :class="[facet.kind, {opens: facet.domain}]" role="listitem" tabindex="0" :title="[facet.label, wordsOf(facet)].filter(Boolean).join(': ')" @keydown="pressedChip($event, facet, at)" @click="edit(facet)">
          <FacetIcon :kind="facet.kind" /><b v-if="facet.label" class="facet-label">{{ facet.label }}</b><span class="facet-words">{{ wordsOf(facet) }}</span>
          <button class="tag-x" type="button" tabindex="-1" :aria-label="t('Delete')" @click.stop="facet.drop()">×</button>
        </span>
      </span>
      <input v-if="canType" v-model="typed.text" class="search" type="search" role="combobox" autocomplete="off" aria-autocomplete="list" :aria-expanded="lines.length > 0" :aria-controls="listId" :aria-activedescendant="lines.length ? `${listId}-${look.at}` : null" :aria-label="t('Search...')" :placeholder="facets.length && !device.phone ? '' : t('Search...')" @keydown="pressed">
      <span v-else class="search" tabindex="0" @keydown.down.prevent="openPanel" />
      <button class="search-toggle" type="button" :aria-expanded="typed.panel" :aria-label="t('Filters')" @click="typed.panel = !typed.panel"><svg v-if="device.phone" viewBox="0 0 20 20" width="20" height="20" aria-hidden="true"><path d="M3 6h14M6 10.5h8M8.500 15h3" fill="none" stroke="currentColor" stroke-width="1.800" stroke-linecap="round" /></svg><template v-else>▾</template></button>
    </div>
    <ul v-if="lines.length && !typed.panel" :id="listId" class="search-offers" role="listbox" :aria-label="t('Search...')">
      <li v-for="(line, at) in lines" :id="`${listId}-${at}`" :key="line.key" class="search-offer" :class="{on: at === look.at, deep: line.deep, none: !line.word}" role="option" :aria-selected="at === look.at" @pointerenter="look.at = at" @mousedown.prevent="take(line)">
        <button v-if="line.model" class="offer-more" :class="{open: look.open === line.key}" type="button" tabindex="-1" :aria-label="t('Choose a record')" @mousedown.prevent.stop="openLine(line)">›</button>
        <span v-if="line.deep">{{ line.shown }}</span><span v-else>{{ t('Search {0} for:', line.label) }} <b>{{ line.shown }}</b></span>
      </li>
    </ul>
    <div v-if="typed.panel && !device.phone" class="search-backdrop" @click="typed.panel = false" />
    <SearchPanel :sorts="sorts" @filter="newFilter" />
    <CustomFilter v-if="editing" :model="action.res_model" :group="editing.group" :domain="editing.domain" @close="editing = null" @add="added" />
  </div>
</template>
