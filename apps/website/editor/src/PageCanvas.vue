<script>
// The page as a visitor sees it, in a frame of its own where nothing of it can run, with a sheet of glass over it: what is
// under the pointer is outlined, a click picks it, dragging moves it on the grid, its edges resize it, and a double click
// opens its words to type in.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, shallowReactive, watch } from 'vue'
import { glassPresses, notify, same, t, takeUp, useSide } from 'studio-kit'

import WordsOnPage from './WordsOnPage.vue'
import { boxOfCells, cellAt, fitted } from './grid.js'
import { plain } from './runs.js'

export default {
  name: 'PageCanvas',
  components: { WordsOnPage },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const frame = ref(null)
    const glass = ref(null)
    const seen = shallowReactive({ height: 600, sections: [], parts: [], over: null, landing: null, near: '', typing: null })
    // review: a drawn page is of the editor's origin, and only its frame's sandbox keeps it from running: every way content gets in
    const first = site.html // the frame's document; later ones are put into it, so that nothing flickers

    // ---- where everything is ----

    const inside = () => frame.value && frame.value.contentDocument
    const boxOf = (element) => {
      const { left, top, right, bottom } = element.getBoundingClientRect()
      return { left, top, right, bottom }
    }
    // Where the words of a piece are typed: in runs that can be bold or lead somewhere, or as plain text.
    const wordsOf = (id) => [...inside().querySelectorAll(`[data-item="${CSS.escape(id)}"] :is([data-words], [data-label])`)]
    const keyOf = (element) => element.dataset.words || element.dataset.label
    function measure() {
      const page = inside()
      if (!page || !page.body) {
        return
      }
      site.fromRight = page.documentElement.dir === 'rtl'
      seen.height = Math.max(400, page.body.offsetHeight)
      seen.sections = [...page.querySelectorAll('[data-section]')].map((element) => {
        const grid = element.querySelector('.grid')
        const style = page.defaultView.getComputedStyle(grid)
        return {
          id: element.dataset.section,
          box: boxOf(element),
          grid: { ...boxOf(grid), fromRight: site.fromRight },
          tracks: style.gridTemplateRows.split(' ').map(parseFloat).filter(Number.isFinite),
          gap: parseFloat(style.rowGap) || 0,
          usual: 3 * parseFloat(page.defaultView.getComputedStyle(page.documentElement).fontSize),
          columns: style.display === 'grid' ? style.gridTemplateColumns.split(' ').length : 1, // on a phone everything stands in one
          items: [...element.querySelectorAll('[data-item]')].map((item) => ({ id: item.dataset.item, box: boxOf(item) })),
        }
      })
      seen.parts = [...page.querySelectorAll('[data-part], [data-entry]')].map((element) => ({ part: element.dataset.part || 'header', entry: element.dataset.entry || '', box: boxOf(element) }))
      // Words being typed in stay over their piece, also when the page was drawn anew under them.
      const element = seen.typing && wordsOf(seen.typing.id).find((one) => keyOf(one) === seen.typing.key)
      if (element) {
        element.style.visibility = 'hidden'
        seen.typing = { ...seen.typing, element, box: boxOf(element) }
      }
    }
    // Another look is another stylesheet; those before it go once the newest is there.
    function takeLook(page, next) {
      const looksOf = (one) => [...one.querySelectorAll('link[href^="/site/assets/theme/"]')]
      const [newest, wanted] = [page, next].map((one) => looksOf(one).at(-1))
      if (newest && wanted && newest.getAttribute('href') !== wanted.getAttribute('href')) {
        const fresh = page.importNode(wanted)
        fresh.addEventListener('load', () => {
          if (looksOf(page).at(-1) === fresh) {
            looksOf(page).forEach((one) => one === fresh || one.remove())
            measure()
          }
        })
        newest.after(fresh)
      }
    }
    function take(html) {
      const page = inside()
      const next = new DOMParser().parseFromString(html, 'text/html')
      if (!page || !page.body) {
        return
      }
      takeLook(page, next)
      page.body.replaceWith(page.importNode(next.body, true))
      for (const name of ['className', 'dir', 'lang']) {
        page.documentElement[name] = next.documentElement[name]
      }
      nextTick().then(measure)
    }
    watch(() => site.html, take)

    const at = (event) => {
      const origin = glass.value.getBoundingClientRect()
      return { x: event.clientX - origin.left, y: event.clientY - origin.top }
    }
    const covers = (box, spot) => spot.x >= box.left && spot.x <= box.right && spot.y >= box.top && spot.y <= box.bottom
    const sectionAt = (spot) => seen.sections.find((section) => covers(section.box, spot)) || null
    const itemAt = (spot) => {
      const section = sectionAt(spot)
      return { section, item: (section && [...section.items].reverse().find((item) => covers(item.box, spot))) || null }
    }
    const placeOf = (box) => ({ left: `${box.left}px`, top: `${box.top}px`, width: `${box.right - box.left}px`, height: `${box.bottom - box.top}px` })

    // A section that was just added is brought into sight.
    watch(
      () => seen.sections,
      async (sections) => {
        const section = sections.find((one) => one.id === site.added)
        if (section) {
          site.added = ''
          await nextTick()
          const canvas = glass.value.closest('.st-canvas')
          canvas.scrollTo({ top: canvas.scrollTop + glass.value.getBoundingClientRect().top - canvas.getBoundingClientRect().top + section.box.top - 60, behavior: 'smooth' })
        }
      },
    )

    // ---- pointing, picking, dragging ----

    // The header, one of its entries, the notice or the footer, where no section is; the innermost of them.
    const partAt = (spot) => [...seen.parts].reverse().find((one) => covers(one.box, spot)) || null
    const point = (event) => {
      const spot = at(event)
      const { section, item } = itemAt(spot)
      const over = item || section || partAt(spot)
      seen.over = over && over.box
    }
    // Dragging a piece: a new one from the panel, or one of the page (`from`: { section, item }), held at `hold`: so many
    // columns from where it begins and rows from its top.
    const dragOf = (item, name, from = null, hold = { col: 0, row: 0 }) => ({
      name,
      scroll: glass.value.closest('.st-canvas'),
      move(event) {
        const spot = at(event)
        const section = sectionAt(spot)
        seen.over = null
        seen.near = section ? section.id : ''
        if (!section || section.columns < 2) {
          seen.landing = null
          return
        }
        const cell = cellAt(section.grid, section.tracks, section.gap, section.usual, spot)
        const put = fitted({ ...item, col: cell.col - hold.col, row: cell.row - hold.row })
        seen.landing = { section: section.id, item: put, box: boxOfCells(section.grid, section.tracks, section.gap, section.usual, put) }
      },

      drop() {
        if (seen.landing && !site.place(seen.landing.section, seen.landing.item, from)) {
          notify(t('There is no room for it here.'))
        }
      },

      end: () => Object.assign(seen, { landing: null, near: '' }),
    })
    site.dragPiece = dragOf
    function pick(event) {
      const spot = at(event)
      const { section, item } = itemAt(spot)
      const part = section ? null : partAt(spot)
      if (part) {
        site.pickPart(part.part, part.entry)
      } else {
        site.pick(section ? section.id : '', item ? item.id : '')
      }
      return site.pickedItem()
    }
    function drag(event, item) {
      if (item) {
        const section = seen.sections.find((one) => one.id === site.picked.section)
        const { col, row } = cellAt(section.grid, section.tracks, section.gap, section.usual, at(event))
        takeUp(event, dragOf(item, site.nameOf(item), { section: section.id, item }, { col: Math.max(0, col - item.col), row: Math.max(0, row - item.row) }))
      }
    }
    const presses = glassPresses({ pick, drag, picked: site.pickedItem })
    const isStill = () => site.looking || Boolean(site.language) // nothing is picked on it
    const press = (event) => isStill() || presses.press(event)
    const tap = (event) => isStill() || presses.tap(event)
    // Pulling an edge: `wide` and `high` say which way it goes.
    function stretch(event, wide, high) {
      const section = seen.sections.find((one) => one.id === site.picked.section)
      const item = site.pickedItem()
      let next = item
      takeUp(event, {
        name: '',
        scroll: glass.value.closest('.st-canvas'),
        move(now) {
          const cell = cellAt(section.grid, section.tracks, section.gap, section.usual, at(now))
          next = fitted({ ...item, span: wide ? Math.min(Math.max(1, cell.col - item.col + 1), 13 - item.col) : item.span, rows: high ? Math.max(1, cell.row - item.row + 1) : item.rows })
          Object.assign(seen, { near: section.id, landing: { box: boxOfCells(section.grid, section.tracks, section.gap, section.usual, next) } })
        },
        drop: () => site.place(section.id, next) || notify(t('There is no room for it here.')),
        end: () => Object.assign(seen, { landing: null, near: '' }),
      })
    }
    const pickedBox = computed(() => {
      if (site.picked && site.picked.part) {
        const part = seen.parts.find((one) => one.part === site.picked.part && one.entry === (site.picked.entry || ''))
        return part ? part.box : null
      }
      const section = site.picked && seen.sections.find((one) => one.id === site.picked.section)
      const item = section && section.items.find((one) => one.id === site.picked.item)
      return item ? item.box : section ? section.box : null
    })
    const canStretch = computed(() => Boolean(site.pickedItem()) && seen.sections.some((section) => section.id === site.picked.section && section.columns > 1))
    const near = computed(() => seen.sections.find((section) => section.id === seen.near) || null)

    // ---- words ----

    // The words under the pointer, or the first of the piece.
    function type(event) {
      if (site.language) {
        notify(t('The page is shown in another language now. Translate its words at the right.'))
        return
      }
      const item = site.pickedItem()
      const places = item ? wordsOf(item.id) : []
      const element = (event && places.find((one) => covers(boxOf(one), at(event)))) || places[0]
      if (element) {
        const key = keyOf(element)
        const isPlain = !element.dataset.words
        const style = inside().defaultView.getComputedStyle(element)
        const taken = Object.fromEntries(['fontFamily', 'fontSize', 'fontWeight', 'fontStyle', 'lineHeight', 'letterSpacing', 'textAlign', 'textWrap', 'color'].map((name) => [name, style[name]]))
        element.style.visibility = 'hidden' // the box stands in its place
        seen.typing = { runs: isPlain ? [{ t: item[key] || '' }] : item[key] || [], box: boxOf(element), style: taken, id: item.id, element, key, isPlain }
      }
    }
    site.typeIn = type
    function say(runs) {
      const { key, isPlain, id } = seen.typing
      const item = site.pickedItem()
      const said = isPlain ? plain(runs).replaceAll('\n', ' ') : runs
      if (item && item.id === id && !same(said, item[key] || (isPlain ? '' : []))) {
        site.setItem({ [key]: said }, `typing ${key}`)
      }
    }
    // Every word is in the draft by now (`say`): closing the box writes nothing, or it would undo what was changed beside it.
    function typed() {
      seen.typing.element.style.visibility = ''
      seen.typing = null
    }

    watch(() => site.looking && seen.typing, (isLeft) => isLeft && typed())
    let watching = null
    onMounted(() => {
      watching = new ResizeObserver(async () => {
        await nextTick()
        measure()
      })
      watching.observe(frame.value)
    })
    onBeforeUnmount(() => {
      watching.disconnect()
      site.dragPiece = null
      site.typeIn = null
    })
    const loaded = () => {
      // The stylesheet and the drawings change how high the page is.
      watching.observe(inside().documentElement)
      take(site.html)
    }
    return { site, frame, glass, seen, first, loaded, point, press, tap, hold: presses.hold, stretch, pickedBox, canStretch, near, placeOf, type, say, typed, t }
  },
}
</script>

<template>
  <div class="ws-page" :style="{height: `${seen.height}px`}">
    <iframe ref="frame" scrolling="no" sandbox="allow-same-origin" :srcdoc="first" :title="site.title" @load="loaded" />
    <div ref="glass" class="st-glass" :class="{still: site.looking}" @pointermove="site.looking || point($event)" @pointerleave="seen.over = null" @pointerdown="press" @click="tap" @touchmove="hold" @dblclick="site.looking || type($event)">
      <template v-if="!site.looking">
        <div v-if="!site.draft.page.content.sections.length && !site.draft.shared.content.footer.length" class="ws-blank"><b>{{ t('This page is empty') }}</b><p>{{ t('Pick a ready section at the right to begin. You can change everything in it.') }}</p><button type="button" class="main st-button" @pointerdown.stop @click="site.tab = 'add'">{{ t('Show me the sections') }}</button></div>
        <div v-if="near" class="ws-columns" :style="placeOf(near.grid)"><i v-for="at in 12" :key="at" /></div>
        <div v-if="seen.over" class="st-over" :style="placeOf(seen.over)" />
        <div v-if="pickedBox && !seen.typing" class="st-picked" :class="{mirrored: site.fromRight, loose: canStretch && !site.language}" :style="placeOf(pickedBox)">
          <template v-if="canStretch"><b class="e ws-pull" :title="t('Pull to make it wider')" @pointerdown.stop.prevent="stretch($event, true, false)" /><b class="s ws-pull" :title="t('Pull to make it higher')" @pointerdown.stop.prevent="stretch($event, false, true)" /><b class="se ws-pull" @pointerdown.stop.prevent="stretch($event, true, true)" /></template></div>
        <div v-if="seen.landing" class="ws-landing" :style="placeOf(seen.landing.box)" />
        <WordsOnPage v-if="seen.typing" :typing="seen.typing" :place="placeOf(seen.typing.box)" @said="say" @done="typed" />
      </template>
    </div>
  </div>
</template>
