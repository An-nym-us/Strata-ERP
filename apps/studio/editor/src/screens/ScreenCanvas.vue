<script>
// A screen of the ERP as people see it, with a sheet of glass over it: what is under the pointer is outlined, a click picks
// it, and dragging takes it somewhere else. Nothing on the form itself can be pressed or typed in here.
import { computed, nextTick, onBeforeUnmount, onMounted, provide, reactive, ref, shallowRef, watch } from 'vue'

import { api } from '@client/server/api.js'
import { t } from '@client/shared/texts.js'
import { holds } from '@client/views/pyexpr.js'
import { listColumns } from '@client/views/views.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { glassPresses, takeUp } from '../kit/dragging.js'
import { useSide } from '../kit/own-side.js'
import { copy } from '../kit/written.js'
import { moved, rolesAt } from './changes.js'
import { EditableNode } from './EditableNode.js'
import SearchPaper from './SearchPaper.vue'
import { isInside, keyOf, mayHold, movable, parentsOf, placeOf, searchList } from './places.js'

const VIEWS = { list: 'list-view', kanban: 'kanban-view', graph: 'graph-view', pivot: 'pivot-view', calendar: 'calendar-view', gantt: 'gantt-view' }

export default {
  name: 'ScreenCanvas',
  components: { EditableNode, SearchPaper, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const paper = ref(null)
    const drawn = new Map() // each part that was drawn -> { node, elements } (EditableNode.js)
    let card = null // on a board: the card under the pointer, or the first; the others are drawn from the same elements
    provide('drawn', drawn)
    const answers = new Map() // what was asked of the server for this record: drawing the form anew asks nothing again
    const form = reactive({
      model: screen.model,
      fields: screen.fields,
      arch: computed(() => screen.arch),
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

    // ---- where everything is ----

    // Shallow, so that an element taken from here is the one in the view and not a wrapped copy of it.
    const boxes = shallowRef([]) // { node, depth, left, top, right, bottom }, those inside after those they are in
    const over = shallowRef(null)
    const hasCard = ref(true)
    const landing = shallowRef(null) // while dragging: { line: {left, top, width, height}, what }
    const around = (elements) => {
      const all = elements.map((element) => element.getBoundingClientRect()).filter((box) => box.width && box.height)
      return all.length ? { left: Math.min(...all.map((box) => box.left)), top: Math.min(...all.map((box) => box.top)), right: Math.max(...all.map((box) => box.right)), bottom: Math.max(...all.map((box) => box.bottom)) } : null
    }
    // A column is as high as the whole table; the table is where columns are put.
    function addColumns(add) {
      const table = paper.value.querySelector('table.grid')
      if (table) {
        const { left, top, right, bottom } = table.getBoundingClientRect()
        add(screen.arch, { left, top, right, bottom })
        const heads = table.querySelectorAll('thead th:not(.check)')
        listColumns(screen.arch, screen.fields).forEach(({ node }, nth) => {
          const box = heads[nth] && heads[nth].getBoundingClientRect()
          add(node, box && { left: box.left, top, right: box.right, bottom })
        })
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
    function measure() {
      if (!paper.value) {
        return
      }
      const origin = paper.value.getBoundingClientRect()
      const parents = parentsOf(screen.arch)
      const found = []
      const add = (node, box) => {
        let depth = 0
        for (let at = parents.get(node); at; at = parents.get(at)) {
          depth += 1
        }
        if (box) {
          found.push({ node, depth, left: box.left - origin.left, top: box.top - origin.top, right: box.right - origin.left, bottom: box.bottom - origin.top })
        }
      }
      if (screen.kind === 'list') {
        addColumns(add)
      }
      const onCard = shownCard()
      for (const { node, elements: all } of drawn.values()) {
        const elements = onCard ? all.filter((element) => onCard.contains(element)) : all
        add(node, node.tag === 'card' ? onCard && elements.length && onCard.getBoundingClientRect() : around(elements))
        if (node.tag === 'notebook' && elements.length) {
          // A tab is drawn by its notebook: its own box is the button.
          const pages = node.children.filter((child) => child.tag === 'page' && !holds(child.attrs.invisible, form.values))
          elements[0].querySelectorAll(':scope > .tabs > .tab').forEach((button, at) => pages[at] && add(pages[at], button.getBoundingClientRect()))
        }
      }
      boxes.value = found.filter(({ node }) => placeOf(screen.arch, node)).sort((one, other) => one.depth - other.depth)
    }
    const at = (event) => {
      const origin = paper.value.getBoundingClientRect()
      return { x: event.clientX - origin.left, y: event.clientY - origin.top }
    }
    const within = (box, { x, y }) => x >= box.left && x <= box.right && y >= box.top && y <= box.bottom
    const under = (event, wanted = () => true) => boxes.value.filter((box) => within(box, at(event)) && wanted(box.node)).pop() || null
    const boxOf = (node) => boxes.value.find((box) => box.node === node) || null
    const frame = (box) => (box ? { left: `${box.left}px`, top: `${box.top}px`, width: `${box.right - box.left}px`, height: `${box.bottom - box.top}px` } : null)

    // ---- dragging ----

    // Nothing is dragged any more.
    function nowhere() {
      landing.value = null
      over.value = null
    }
    // The innermost thing under the pointer that may hold what is dragged: for a page its notebook, wherever the pointer is.
    function holderFor(event, node, parents) {
      if (node.tag === 'page') {
        return boxOf(parents.get(node) || boxes.value.map((box) => box.node).find((one) => mayHold(one, node)))
      }
      const pageOpen = under(event, (one) => one.tag === 'page')
      return under(event, (one) => mayHold(one, node) && !isInside(parents, one, node)) || (pageOpen && parents.get(pageOpen.node) && mayHold(pageOpen.node, node) ? pageOpen : null)
    }
    // Where the line stands that shows the place: at the top of what is empty, else at the edge of the thing it comes before or
    // after, upright where things stand beside each other.
    function lineAt(holder, target, isBefore, flat) {
      if (!target) {
        return { left: holder.left, top: holder.top + 6, right: holder.right, bottom: holder.top + 9 }
      }
      const edge = flat ? (isBefore ? target.left : target.right) : isBefore ? target.top : target.bottom
      return flat ? { left: edge - 2, right: edge + 1, top: target.top, bottom: target.bottom } : { left: target.left, right: target.right, top: edge - 2, bottom: edge + 1 }
    }
    // The nearest place in the innermost thing under the pointer that may hold what is dragged.
    function aim(event, node, parents) {
      const holder = holderFor(event, node, parents)
      over.value = holder
      if (!holder) {
        landing.value = null
        return
      }
      const flat = ['header', 'notebook', 'list', 'footer'].includes(holder.node.tag) || (node.tag === 'group' && holder.node.tag === 'group')
      const spot = at(event)
      // A search has three lists beside each other: what is taken from one goes back into it.
      const isBeside = (child) => holder.node.tag !== 'search' || searchList(child) === searchList(node)
      const row = holder.node.children.filter((child) => child !== node && boxOf(child) && isBeside(child)).map(boxOf)
      const next = row.find((box) => (flat ? spot.x < (box.left + box.right) / 2 && spot.y < box.bottom : spot.y < (box.top + box.bottom) / 2))
      const target = next || row[row.length - 1]
      landing.value = { line: frame(lineAt(holder, target, Boolean(next), flat)), where: next ? 'before' : target ? 'after' : 'inside', at: screen.homeOf(target ? target.node : holder.node) }
    }
    function land(home) {
      const { where, at: target } = landing.value || {}
      if (target) {
        screen.change((changes) => moved(changes, home, where, target))
      }
    }
    // Something new from the panel, on its way to its place.
    screen.dragNew = (element, name) => {
      const node = screen.asNode(element)
      const parents = parentsOf(screen.arch)
      return { name, scroll: paper.value.closest('.st-canvas'), move: (now) => aim(now, node, parents), drop: () => landing.value && screen.add(element, landing.value.where, landing.value.at), end: nowhere }
    }

    // ---- pointing and picking ----

    // On a board the card under the pointer becomes the one whose parts are measured.
    const takeCard = (event) => {
      const now = screen.kind === 'kanban' && document.elementsFromPoint(event.clientX, event.clientY).find((element) => element.matches('article.card'))
      if (now && now !== card) {
        card = now
        measure()
      }
    }
    const point = (event) => {
      takeCard(event)
      over.value = under(event)
    }
    function pick(event) {
      takeCard(event) // a finger was nowhere before
      measure()
      const found = under(event)
      screen.pick(found && found.node)
      if (found && found.node.tag === 'page') {
        const book = parentsOf(screen.arch).get(found.node)
        form.tabs[book.children.map((child) => (child.attrs && (child.attrs.name || child.attrs.string)) || '').join('|')] = found.node.attrs.name || found.node.attrs.string
        nextTick().then(measure)
      }
      return found && found.node
    }
    function drag(event, node) {
      const parents = parentsOf(screen.arch)
      if (node && movable(parents, node)) {
        const home = screen.picked
        takeUp(event, { name: screen.nameNow(home), scroll: paper.value.closest('.st-canvas'), move: (now) => aim(now, node, parents), drop: () => land(home), end: nowhere })
      }
    }

    // ---- marks ----

    const shown = computed(() => new Map(boxes.value.map((box) => [keyOf(screen.homeOf(box.node)), box])))
    const marks = computed(() => {
      const changed = new Map(screen.homes.map((change) => [keyOf(change.what), change.what]))
      return [...changed].map(([key, home]) => ({ key, box: shown.value.get(key), kept: rolesAt(screen.homes, home) })).filter((mark) => mark.box)
    })
    const pickedBox = computed(() => shown.value.get(keyOf(screen.picked)) || null)
    const canDrag = computed(() => Boolean(pickedBox.value) && movable(parentsOf(screen.arch), pickedBox.value.node))
    const { press, tap, hold } = glassPresses({ pick, drag, picked: () => pickedBox.value?.node })

    let watching = null
    // A list or a board gets its records after it is drawn, without growing: measured again when something in it came or went.
    let isWaiting = false
    const measureSoon = () => {
      if (VIEWS[screen.kind] && !isWaiting) {
        isWaiting = true
        requestAnimationFrame(() => {
          isWaiting = false
          measure()
        })
      }
    }
    // The glass changes with every move of the pointer: only what is under it counts.
    const drawing = new MutationObserver((changes) => changes.some((change) => !change.target.closest?.('.st-glass')) && measureSoon())
    onMounted(() => {
      watching = new ResizeObserver(measure)
      watching.observe(paper.value)
      drawing.observe(paper.value, { childList: true, subtree: true })
      measure()
    })
    onBeforeUnmount(() => {
      watching.disconnect()
      drawing.disconnect()
      screen.dragNew = null
    })
    watch(
      () => screen.version,
      async () => {
        await nextTick()
        measure()
      },
    )
    const listed = computed(() => ({ ...screen.views, [screen.kind]: screen.arch }))
    const trail = computed(() => ({ action: screen.action.id, record: '', links: [], from: null }))
    const kindAt = (key) => location.hash.replace(/[^/]*$/u, key)
    return { VIEWS, measureSoon, hasCard, listed, trail, crumbs: [], kindAt, screen, form, paper, over, landing, marks, pickedBox, canDrag, frame, point, press, tap, hold, t }
  },
}
</script>

<template>
  <nav v-if="screen.kinds.length > 1" class="st-kinds"><a v-for="one in screen.kinds" :key="one.key" :href="kindAt(one.key)" :class="{on: one.key === screen.address}">{{ one.label }}</a></nav>
  <p v-if="screen.kind === 'kanban' && !hasCard" class="st-warning">{{ t('There is no record to show as a card yet. Make one, and its card can be arranged here.') }}</p>
  <div ref="paper" class="st-screen" :class="[`kind-${screen.kind}`, {looking: screen.looking}]" @animationend="measureSoon" @transitionend="measureSoon">
    <component :is="VIEWS[screen.kind]" v-if="VIEWS[screen.kind]" :key="screen.version" :kind="screen.kind" :action="screen.action" :screens="listed" :trail="trail" :crumbs="crumbs" />
    <SearchPaper v-else-if="screen.kind === 'search'" :key="screen.version" :arch="screen.arch" :fields="screen.fields" />
    <EditableNode v-else :key="screen.version" :node="screen.arch" />
    <div v-if="screen.looking" class="st-glass" />
    <div v-else class="st-glass" @pointermove="point" @pointerleave="over = null" @pointerdown.prevent="press" @click="tap" @touchmove="hold">
      <div v-if="over" class="st-over" :style="frame(over)" />
      <div v-for="mark in marks" :key="mark.key" class="st-changed" :style="frame(mark.box)" :title="mark.kept.length ? t('Only for {0}', mark.kept.map(screen.roleName).join(', ')) : ''"><StudioIcon v-if="mark.kept.length" name="lock" :size="13" /></div>
      <div v-if="pickedBox" class="st-picked" :class="{loose: canDrag}" :style="frame(pickedBox)" />
      <div v-if="landing" class="st-landing" :style="landing.line" />
    </div>
  </div>
</template>
