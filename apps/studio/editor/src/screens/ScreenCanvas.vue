<script>
// A screen of the ERP as people see it, with a sheet of glass over it (pointing.js). Nothing on the screen itself can be pressed or
// typed in here, nor reached with the keys: what stands on it is listed in the panel (PickList.vue). A form is shown with a record, and
// what is there only at times is drawn pale where it is not there for that one.
import { computed, nextTick, onBeforeUnmount, onMounted, provide, reactive, ref, watch } from 'vue'

import { api } from '@client/server/api.js'
import { nameOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { holds } from '@client/views/pyexpr.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { copy } from '../kit/written.js'
import { useOnPhone } from './on-phone.js'
import { EditableList, EditableNode } from './EditableNode.js'
import LaterLine from './LaterLine.vue'
import NeedsDialog from './NeedsDialog.vue'
import OtherRecord from './OtherRecord.vue'
import PointingGlass from './PointingGlass.vue'
import ScreenKinds from './ScreenKinds.vue'
import SearchPaper from './SearchPaper.vue'
import { whenAt } from './changes.js'
import { isInside, parentsOf } from './places.js'
import { usePointing } from './pointing.js'

const VIEWS = { list: EditableList, kanban: 'kanban-view', graph: 'graph-view', pivot: 'pivot-view', calendar: 'calendar-view', gantt: 'gantt-view' }
const ALWAYS = ['1', 'True'] // what is hidden so is not there at any time

export default {
  name: 'ScreenCanvas',
  components: { EditableNode, LaterLine, NeedsDialog, OtherRecord, PointingGlass, ScreenKinds, SearchPaper, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const seen = () => screen.later.seen
    const paper = ref(null)
    const drawn = new Map() // each part that was drawn -> { node or heading, elements } (EditableNode.js)
    let card = null // on a board: the card under the pointer, or the first; the others are drawn from the same elements
    provide('drawn', drawn)
    const answers = new Map() // what was asked of the server for this record: drawing the form anew asks nothing again
    const form = reactive({
      model: screen.model,
      fields: screen.fields,
      arch: computed(() => seen()),
      values: copy(screen.record.values),
      id: screen.record.id,
      locked: false,
      busy: false,
      touched: 0,
      lines: {},
      lineFields: {},
      waits: new Set(),
      tabs: {},
      documents: [],
      setValue() {},
      commit() {},
      settle: async () => false,
      press() {},
      openLink() {},
      ask(model, action, body) {
        const key = JSON.stringify([model, action, body])
        answers.set(key, answers.get(key) || api.model(model, action, body, true))
        return answers.get(key).then(copy)
      },
    })
    provide('form', form)
    // Drawn anew, a form begins again with the record it is shown with, which may be another one, and with its lines.
    watch(
      () => screen.version,
      () => Object.assign(form, { values: copy(screen.record.values), id: screen.record.id, lines: {}, lineFields: {} }),
    )
    const isChoosing = ref(false) // another record
    const recordName = computed(() => (screen.kind === 'form' && screen.record?.id ? nameOf(screen.model, screen.record.id) : ''))
    useOnPhone(() => screen.looking && screen.kind === 'form')

    // ---- what is not shown for this record ----

    // Whether an element of a form is drawn all the same: what Studio shows only at times, and what is picked with all it stands in. A
    // column stays whatever its condition says, which is about each line.
    function isPale(node) {
      const { invisible } = node.attrs || {}
      if (screen.kind !== 'form' || screen.looking || !invisible || ALWAYS.includes(invisible) || !holds(invisible, form.values)) {
        return false
      }
      const own = screen.later.own.get(node)
      const home = own && screen.homeOf(own)
      return Boolean(home) && !home.lines && (isInside(parentsOf(screen.arch), screen.pickedNode(), own) || Boolean(whenAt(screen.homes, home, 'invisible')))
    }
    const withoutCondition = (node) => (isPale(node) ? { ...node, attrs: { ...node.attrs, invisible: '' } } : node)
    // A notebook asks itself which of its tabs are there.
    provide('drawnAs', (node) => (node.tag === 'notebook' && node.children.some(isPale) ? { ...withoutCondition(node), children: node.children.map(withoutCondition) } : withoutCondition(node)))
    const isTabThere = (page) => isPale(page) || !holds(page.attrs.invisible, form.values)
    // Whatever is picked, also from the list in the panel, is on a tab that is open.
    function openTabs() {
      const [picked, parents] = [screen.pickedNode(), parentsOf(seen())]
      const [drawnOne] = [...screen.later.own].find(([, mine]) => mine === picked) || []
      for (let node = drawnOne; node; node = parents.get(node)) {
        if (node.tag === 'page') {
          form.tabs[parents.get(node).children.map((child) => (child.attrs && (child.attrs.name || child.attrs.string)) || '').join('|')] = node.attrs.name || node.attrs.string
        }
      }
    }

    // ---- where everything is ----

    const hasCard = ref(true)
    const around = (elements) => {
      const all = elements.map((element) => element.getBoundingClientRect()).filter((box) => box.width && box.height)
      return all.length ? { left: Math.min(...all.map((box) => box.left)), top: Math.min(...all.map((box) => box.top)), right: Math.max(...all.map((box) => box.right)), bottom: Math.max(...all.map((box) => box.bottom)) } : null
    }
    // A column is as high as the whole table; the table is where columns are put. A column that is not drawn has no box. `list`: the element
    // of the view, whose table is in one of `holders`.
    function addColumns(add, list, holders) {
      const table = holders.map((one) => one.querySelector('table.grid')).find(Boolean)
      if (table) {
        const { left, top, right, bottom } = table.getBoundingClientRect()
        add(list, { left, top, right, bottom })
        const heads = new Map([...drawn.values()].map(({ heading, elements }) => [heading, elements]))
        for (const node of list.children.filter((child) => heads.has(child.attrs))) {
          const box = around(heads.get(node.attrs))
          add(node, box && { ...box, top, bottom })
        }
      }
    }
    // On a board the card things are picked on: the one under the pointer, or the first. Null anywhere else.
    function shownCard() {
      if (screen.kind !== 'kanban') {
        return null
      }
      card = card && paper.value.contains(card) ? card : paper.value.querySelector('article.card')
      hasCard.value = Boolean(card)
      return card
    }
    // A tab is drawn by its notebook: its own box is the button. What is let go on the open page stands in the tab as well.
    function addTabs(add, notebook, element) {
      const pages = notebook.children.filter((child) => child.tag === 'page' && isTabThere(child))
      const buttons = [...element.querySelectorAll(':scope > .tabs > .tab')].slice(0, pages.length)
      buttons.forEach((button, at) => {
        add(pages[at], button.getBoundingClientRect())
        if (button.matches('.on')) {
          add(pages[at], around([...element.querySelectorAll(':scope > .tab-page')]), true)
        }
      })
    }
    function drawings(add) {
      if (screen.kind === 'list') {
        addColumns(add, seen(), [paper.value])
      }
      const onCard = shownCard()
      for (const { node, elements: all } of [...drawn.values()].filter((one) => one.node)) {
        const elements = onCard ? all.filter((element) => onCard.contains(element)) : all
        add(node, node.tag === 'card' ? onCard && elements.length && onCard.getBoundingClientRect() : around(elements))
        if (node.tag === 'notebook' && elements.length) {
          addTabs(add, node, elements[0])
        }
        const lines = screen.kind === 'form' && node.tag === 'field' && node.children.find((child) => child.tag === 'list')
        if (lines) {
          addColumns(add, lines, elements)
        }
      }
    }
    // The other card a pointer comes over is the one that is measured from then on.
    const pointed = (event) => {
      const isUnder = ({ left, right, top, bottom }) => event.clientX >= left && event.clientX <= right && event.clientY >= top && event.clientY <= bottom
      const now = screen.kind === 'kanban' && [...paper.value.querySelectorAll('article.card')].find((element) => isUnder(element.getBoundingClientRect()))
      const isOther = Boolean(now) && now !== card
      card = now || card
      return isOther
    }
    const pointing = usePointing(screen, { paper, drawings, pointed, isPale })
    watch(
      () => screen.picked,
      async () => {
        openTabs()
        await nextTick()
        pointing.measure()
      },
    )
    watch(() => screen.version, openTabs, { immediate: true }) // what is new is picked before it is drawn, and so is what still was from before

    // A list, a board or the lines on a form get their records after they are drawn: measured again when something in them came or went.
    let isWaiting = false
    const measureSoon = () => {
      if (!isWaiting) {
        isWaiting = true
        requestAnimationFrame(() => {
          isWaiting = false
          pointing.measure()
        })
      }
    }
    // The glass, the bar and the menu change with every move of the pointer: only what is under them counts.
    const drawing = new MutationObserver(measureSoon)
    const shown = ref(null)
    onMounted(() => drawing.observe(shown.value, { childList: true, subtree: true }))
    onBeforeUnmount(() => drawing.disconnect())
    const listed = computed(() => ({ ...screen.views, [screen.kind]: seen() }))
    const trail = computed(() => ({ action: screen.action.id, record: '', links: [], from: null }))
    return { VIEWS, seen, measureSoon, hasCard, isChoosing, recordName, listed, trail, crumbs: [], screen, form, paper, shown, pointing, t }
  },
}
</script>

<template>
  <ScreenKinds />
  <p v-if="screen.kind === 'kanban' && !hasCard" class="st-warning">{{ t('There is no record to show as a card yet. Make one, and its card can be arranged here.') }}</p>
  <LaterLine v-if="screen.later.views.length && !screen.looking" />
  <p v-if="recordName" class="st-shown"><StudioIcon name="eye" /><span>{{ t('Shown with {0}', recordName) }}</span><button type="button" class="st-button" @click="isChoosing = true">{{ t('Another record') }}</button></p>
  <OtherRecord v-if="isChoosing" @close="isChoosing = false" />
  <NeedsDialog v-if="screen.question" :question="screen.question" />
  <div ref="paper" class="st-screen" :class="[`kind-${screen.kind}`, {looking: screen.looking}]" @animationend="measureSoon" @transitionend="measureSoon">
    <div ref="shown" inert>
      <component :is="VIEWS[screen.kind]" v-if="VIEWS[screen.kind]" :key="screen.version" :kind="screen.kind" :action="screen.action" :screens="listed" :trail="trail" :crumbs="crumbs" />
      <SearchPaper v-else-if="screen.kind === 'search'" :key="screen.version" :arch="seen()" :fields="screen.fields" />
      <EditableNode v-else :key="screen.version" :node="seen()" />
    </div>
    <PointingGlass :pointing="pointing" />
  </div>
</template>
