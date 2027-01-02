<script>
// The debug view of one view's XML: its elements as a tree that folds, with a search box that
// jumps to matching tags, attribute names and values and text, and a button on each element that
// copies the XPath an app would write to change it. With `views` each element says which app's view wrote it, and is chosen
// with a press (`pick`, its path). It asks the server nothing and changes nothing.
import { computed, onBeforeUnmount, ref, watch } from 'vue'

import { t } from '../shared/texts.js'
import WriterMark from './WriterMark.vue'
import { writersOf } from './view-marks.js'
import { allFoldPaths, findRows, initiallyOpen, pathsAbove, readViewTree, treeRows, xpathOf } from './view-tree.js'

export default {
  name: 'ViewTree',
  components: { WriterMark },
  // views: { id: { name, app } }, those that had to do with the screen; picked: the path of the element that is chosen
  props: { arch: { type: String, required: true }, views: { type: Object, default: null }, picked: { type: String, default: '' } },
  emits: ['pick'],

  setup(props, { expose }) {
    expose({})
    const typed = ref('')
    const open = ref(new Set())
    const at = ref(0)
    const copied = ref(null) // { path, ok }: the row whose XPath was just copied, and whether it worked

    const parsed = computed(() => readViewTree(props.arch))
    const root = computed(() => parsed.value.root)
    const matches = computed(() => findRows(root.value, typed.value))
    const rows = computed(() => treeRows(root.value, open.value, typed.value))
    const searching = computed(() => typed.value.trim() !== '')
    const currentPath = computed(() => matches.value[at.value] || '')
    const countText = computed(() => {
      if (!searching.value) {
        return ''
      }
      return matches.value.length ? t('{0} of {1}', at.value + 1, matches.value.length) : t('Nothing found')
    })

    // Adds the ancestors that hide a row, without closing anything that is already open.
    const reveal = (path) => {
      const above = pathsAbove(path)
      if (!above.some((one) => !open.value.has(one))) {
        return
      }
      const next = new Set(open.value)
      for (const one of above) {
        next.add(one)
      }
      open.value = next
    }

    const toggle = (path) => {
      const next = new Set(open.value)
      if (next.has(path)) {
        next.delete(path)
      } else {
        next.add(path)
      }
      open.value = next
    }
    const unfoldAll = () => {
      open.value = new Set(allFoldPaths(root.value))
    }
    const foldAll = () => {
      open.value = new Set()
    }
    const jump = (step) => {
      const found = matches.value
      if (!found.length) {
        return
      }
      at.value = (at.value + step + found.length) % found.length
      reveal(found[at.value])
    }
    const findPrevious = () => jump(-1)
    const findNext = () => jump(1)
    const enterSearch = (event) => {
      event.preventDefault()
      jump(event.shiftKey ? -1 : 1)
    }

    // The XPath is worked out only when its copy button is pressed, never while drawing or hovering.
    let copiedTimer = 0
    const copyXPath = async (row) => {
      const text = xpathOf(root.value, row.path)
      if (!text) {
        return
      }
      let ok = true
      try {
        await navigator.clipboard.writeText(text)
      } catch {
        ok = false
      }
      copied.value = { path: row.path, ok }
      clearTimeout(copiedTimer)
      copiedTimer = setTimeout(() => (copied.value = null), 1600)
    }
    onBeforeUnmount(() => clearTimeout(copiedTimer))

    const copyLabel = (row) => {
      if (copied.value && copied.value.path === row.path) {
        return copied.value.ok ? t('Copied') : t('Copy failed')
      }
      return t('Copy XPath')
    }
    const foldLabel = (row) => (row.isOpen ? t('Fold {0}', row.tag) : t('Unfold {0}', row.tag))

    watch(
      root,
      (now) => {
        open.value = new Set(initiallyOpen(now))
        at.value = 0
        if (matches.value.length) {
          reveal(matches.value[0])
        }
      },
      { immediate: true },
    )
    watch(typed, () => {
      at.value = 0
      if (matches.value.length) {
        reveal(matches.value[0])
      }
    })

    // untested: the template, its styles and the clipboard are used in the browser; node tests cover view-tree.js.
    return {
      t,
      typed,
      parsed,
      open,
      matches,
      rows,
      copied,
      currentPath,
      countText,
      toggle,
      unfoldAll,
      foldAll,
      findPrevious,
      findNext,
      enterSearch,
      copyXPath,
      copyLabel,
      foldLabel,
      writersOf,
    }
  },
}
</script>

<template>
  <div class="view-tree">
    <div v-if="parsed.problem" class="view-tree-problem" role="alert">
      <p>{{ t(parsed.problem) }}</p>
      <pre class="view-tree-raw">{{ arch }}</pre>
    </div>
    <template v-else>
      <div class="view-tree-tools">
        <input
          v-model="typed"
          class="f-input view-tree-search"
          type="search"
          :placeholder="t('Search the XML')"
          :aria-label="t('Search the XML')"
          @keydown.enter="enterSearch"
        >
        <span class="view-tree-count" role="status" aria-live="polite">{{ countText }}</span>
        <button class="btn quiet" type="button" :disabled="!matches.length" @click="findPrevious">{{ t('Previous') }}</button>
        <button class="btn quiet" type="button" :disabled="!matches.length" @click="findNext">{{ t('Next') }}</button>
        <span class="grow" />
        <button class="btn quiet" type="button" @click="unfoldAll">{{ t('Unfold all') }}</button>
        <button class="btn quiet" type="button" :disabled="!open.size" @click="foldAll">{{ t('Fold all') }}</button>
      </div>
      <div class="view-tree-rows">
        <div
          v-for="row in rows"
          :key="row.path"
          class="view-tree-row"
          :class="{'view-tree-found': row.found, 'view-tree-current': row.path === currentPath, 'view-tree-text-row': !row.tag, 'view-tree-picked': views && row.path === picked}"
          :style="{'--depth': row.depth, '--hue': `var(--series-${row.depth % 6 + 1})`}"
        >
          <button
            v-if="row.folds"
            class="view-tree-fold"
            type="button"
            :aria-expanded="row.isOpen"
            :aria-label="foldLabel(row)"
            @click="toggle(row.path)"
          >{{ row.isOpen ? '▾' : '▸' }}</button>
          <span v-else class="view-tree-fold-space" aria-hidden="true" />
          <span class="view-tree-code">
            <template v-if="row.tag">
              <span class="view-tree-punct">&lt;</span><span class="view-tree-tag">{{ row.tag }}</span>
              <template v-for="(attr, place) in row.attrs" :key="`${row.path} ${place}`">
                <span class="view-tree-attr">{{ attr[0] }}</span><span class="view-tree-punct">=</span><span class="view-tree-value">"{{ attr[1] }}"</span>
              </template>
              <span class="view-tree-punct">{{ row.folds ? '>' : '/>' }}</span>
            </template>
            <span v-else class="view-tree-text">{{ row.text }}</span>
          </span>
          <template v-if="views && row.marks">
            <WriterMark v-for="writer in writersOf(row.marks, views)" :key="writer.view" :writer="writer" />
          </template>
          <button v-if="views && row.tag" class="view-tree-copy" type="button" :aria-pressed="row.path === picked" @click="$emit('pick', row.path)">{{ t('Change') }}</button>
          <button
            v-if="row.tag && !views"
            class="view-tree-copy"
            type="button"
            :class="{done: copied && copied.path === row.path && copied.ok, failed: copied && copied.path === row.path && !copied.ok}"
            @click="copyXPath(row)"
          >{{ copyLabel(row) }}</button>
        </div>
      </div>
    </template>
  </div>
</template>
