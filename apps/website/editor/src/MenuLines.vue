<script>
// The lines of the website's menu, dragged into order and one under another, each folding open to what it says and where it leads.
// They stand in the panel (EditHeader.vue, `inPanel`) and in the window with the pages (PagePicker.vue), as long as a page is open: the
// menu is part of a draft. What a change makes of the menu is written in menu-lines.js.
import { computed, ref } from 'vue'
import { StudioIcon, notify, t, useLines, useSide } from 'studio-kit'

import PageLock from './PageLock.vue'
import PieceField from './PieceField.vue'
import { IS_WIDE, NARROW, TITLE, TO, WIDE } from './menu-fields.js'
import { MOST_ENTRIES, added, changed, isUnnamed, landsBefore, mayStand, movedTo, nameOfEntry, rowsOf, saidOfMove, without } from './menu-lines.js'
import { isPrivate } from './opening.js'
import { pageLedTo, placesToGo, troubleWith } from './page-check.js'

const SAID_FOR = 9 // seconds

export default {
  name: 'MenuLines',
  components: { PageLock, PieceField, StudioIcon },
  props: { inPanel: Boolean },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const list = ref(null)
    const opened = ref('') // the key of the row that was just added: it stands open
    const menu = computed(() => site.draft.shared.content.menu)
    const around = computed(() => placesToGo({ sections: site.draft.page.content.sections, footer: site.draft.shared.content.footer, pages: site.pages, open: site.page?.id, addresses: site.kit.addresses }))
    // Why a row leads nobody, in words; '' where it does, or where it only opens to more.
    const troubleOf = ({ under, entry }) => {
      if (entry.list?.length) {
        return ''
      }
      const trouble = troubleWith(entry.to || '', around.value)
      return trouble ? t('Leads to {0}', trouble) : entry.to || under ? '' : t('Leads nowhere')
    }
    // The private page a row leads to: the menu says it only to who may open it, and so on private pages alone. None for any other.
    const privatePageOf = ({ entry }) => {
      const page = entry.list?.length ? undefined : pageLedTo(entry.to || '', site.pages)
      return isPrivate(page) ? page : null
    }
    const fieldsOf = ({ under, entry }) => {
      const holder = menu.value.find(({ id }) => id === under)
      return holder ? (holder.wide ? WIDE : NARROW).line : [TITLE, entry.list?.length ? IS_WIDE : TO]
    }
    const rows = computed(() => rowsOf(menu.value).map((row) => ({ ...row, name: nameOfEntry(row.entry), fields: fieldsOf(row), trouble: troubleOf(row), page: privatePageOf(row), isFull: (row.entry.list || []).length >= NARROW.most })))
    const rowOf = (key) => rows.value.find((row) => row.key === key)
    const change = (next, words = '', key = '') => {
      site.setMenu(next, key)
      if (words) {
        notify(words, 'ok', null, null, SAID_FOR) // it is done, and this has to be read
      }
    }

    const set = (key, more, typed) => {
      const page = more.to && isUnnamed(rowOf(key)?.entry || {}) && site.pages.find((one) => site.addressOf(one) === more.to)
      const next = changed(menu.value, key, page ? { ...more, title: page.name } : more)
      if (next) {
        change(next, '', typed && `${typed} ${key}`)
      }
    }
    const add = (under = '') => {
      const one = added(menu.value, under)
      change(one.menu, one.said)
      opened.value = one.key
      if (!under && props.inPanel) {
        site.pickPart('header', one.key)
      }
    }
    const remove = (key) => change(without(menu.value, key))
    const { landing, take, press, said } = useLines({
      list: () => list.value,
      nests: true,
      nameOf: (key) => rowOf(key)?.name || '',
      mayStand: (key, place) => mayStand(menu.value, key, place),
      put: (key, place) => change(movedTo(menu.value, key, place), saidOfMove(menu.value, key, place)),
    })
    const landsAt = computed(() => (landing.value ? landsBefore(rows.value, landing.value) : -1))
    const isOpen = ({ key }) => key === opened.value || key === site.picked?.entry
    return { landing, take, press, said, list, menu, rows, set, add, remove, landsAt, isOpen, MORE: NARROW.label, MOST_ENTRIES, t }
  },
}
</script>

<template>
  <div class="ws-menu">
    <h3 v-if="!inPanel">{{ t('Menu') }}</h3>
    <p v-if="menu.length > 1" class="st-hint">{{ t('Drag by the dots. Further in puts one under another.') }}</p>
    <div ref="list" class="ws-lines">
      <template v-for="(row, at) in rows" :key="row.key">
        <div v-if="landsAt === at" class="st-line-landing" :class="{under: landing.under}" />
        <div class="ws-line" :class="{under: row.under}" :data-line="row.key" :data-under="row.under || null" :data-of="row.under || row.key">
          <button v-if="rows.length > 1" type="button" class="st-grip" :aria-label="t('Move {0}. The arrow keys move it.', row.name)" @pointerdown="take($event, row.key)" @keydown="press($event, row.key)"><StudioIcon name="grip" :size="14" /></button>
          <details :open="isOpen(row)"><summary><span class="ws-line-name">{{ row.name }}<PageLock v-if="row.page" :page="row.page" /></span><span v-if="row.trouble" class="ws-trouble">{{ row.trouble }}</span></summary><div class="ws-line-body" :data-field="row.under ? 'list' : null">
            <PieceField v-for="field in row.fields" :key="field.key" :data-field="row.under ? null : field.key" everywhere :field="field" :of="row.entry" @set="({more, key}) => set(row.key, more, key)" />
            <p v-if="row.page" class="st-hint">{{ t('It shows on private pages only. For a way in from everywhere, put a link in the footer or the button at the top.') }}</p>
            <div v-if="!row.under"><span class="st-label">{{ MORE }}</span><button type="button" class="st-button" :disabled="row.isFull" @click="add(row.key)"><StudioIcon name="plus" />{{ t('One more under it') }}</button></div>
          </div></details>
          <span class="ws-line-acts"><button type="button" :title="t('Remove')" @click="remove(row.key)"><StudioIcon name="x" :size="14" /></button></span>
        </div>
      </template>
      <div v-if="landsAt === rows.length" class="st-line-landing" :class="{under: landing.under}" />
    </div>
    <button type="button" class="st-button" :disabled="menu.length >= MOST_ENTRIES" @click="add()"><StudioIcon name="plus" />{{ t('One more entry') }}</button>
    <p class="st-only-read" role="status">{{ said }}</p>
  </div>
</template>
