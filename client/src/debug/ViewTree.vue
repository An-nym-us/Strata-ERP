<script>
// The debug view of one view's XML: its elements as a tree that folds, with a search box that
// jumps to matching tags, attribute names and values and text, and a button on each element that
// copies the XPath an app would write to change it. It asks the server nothing and changes nothing.
import { computed, onBeforeUnmount, ref, watch } from 'vue'

import { t } from '../shared/texts.js'
import { allFoldPaths, findRows, initiallyOpen, pathsAbove, readViewTree, treeRows, xpathOf } from './view-tree.js'

export default {
  name: 'ViewTree',
  props: { arch: { type: String, required: true } },
  setup(props) {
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
      <span class="grow"></span>
      <button class="btn quiet" type="button" @click="unfoldAll">{{ t('Unfold all') }}</button>
      <button class="btn quiet" type="button" :disabled="!open.size" @click="foldAll">{{ t('Fold all') }}</button>
    </div>
    <div class="view-tree-rows">
      <div
        v-for="row in rows"
        :key="row.path"
        class="view-tree-row"
        :class="{ 'view-tree-found': row.found, 'view-tree-current': row.path === currentPath, 'view-tree-text-row': !row.tag }"
        :style="{ '--depth': row.depth, '--hue': `var(--series-${(row.depth % 6) + 1})` }"
      >
        <button
          v-if="row.folds"
          class="view-tree-fold"
          type="button"
          :aria-expanded="row.isOpen"
          :aria-label="foldLabel(row)"
          @click="toggle(row.path)"
        >{{ row.isOpen ? '▾' : '▸' }}</button>
        <span v-else class="view-tree-fold-space" aria-hidden="true"></span>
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
        <button
          v-if="row.tag"
          class="view-tree-copy"
          type="button"
          :class="{ done: copied && copied.path === row.path && copied.ok, failed: copied && copied.path === row.path && !copied.ok }"
          @click="copyXPath(row)"
        >{{ copyLabel(row) }}</button>
      </div>
    </div>
  </template>
</div>
</template>

<style>
.view-tree { display: flex; flex-direction: column; gap: 8px; min-width: 0; color: var(--ink); font-family: Consolas, 'Cascadia Mono', Menlo, monospace; font-size: 13px; line-height: 1.55; }
.view-tree-tools { display: flex; align-items: center; flex-wrap: wrap; gap: 6px; }
.view-tree-search { width: 260px; max-width: 100%; }
.view-tree-count { min-width: 72px; color: var(--ink-soft); font-size: 12px; font-variant-numeric: tabular-nums; }
.view-tree-rows { border: 1px solid var(--line); border-radius: var(--radius); background: var(--paper); overflow: auto; }
.view-tree-row { position: relative; display: flex; align-items: flex-start; gap: 4px; min-height: 24px; padding: 2px 8px 2px calc(8px + var(--depth, 0) * 18px); border-bottom: 1px solid var(--line-soft); animation: view-tree-open var(--dur-fast) var(--ease-out); }
.view-tree-row:last-child { border-bottom: 0; }
.view-tree-row:hover { background: var(--hover); }
/* Rainbow guides: each level of the tree its own colour, the same as its tags, six in turn, so a deep tree reads level by level. */
.view-tree-row::before { content: ''; position: absolute; top: 0; bottom: 0; left: 8px; width: calc(var(--depth, 0) * 18px); pointer-events: none; opacity: 0.55; background-image: repeating-linear-gradient(to right, var(--series-1) 0 1px, transparent 1px 18px, var(--series-2) 18px 19px, transparent 19px 36px, var(--series-3) 36px 37px, transparent 37px 54px, var(--series-4) 54px 55px, transparent 55px 72px, var(--series-5) 72px 73px, transparent 73px 90px, var(--series-6) 90px 91px, transparent 91px 108px); }
.view-tree-row.view-tree-found { background: var(--accent-soft); }
.view-tree-row.view-tree-current { box-shadow: inset 2px 0 0 var(--accent); }
.view-tree-fold, .view-tree-fold-space { flex: none; display: inline-flex; align-items: center; justify-content: center; width: 18px; height: 18px; }
.view-tree-fold { margin: 1px 0 0; padding: 0; border: 0; border-radius: 3px; background: none; color: var(--ink-soft); font: inherit; line-height: 1; cursor: pointer; }
.view-tree-fold:hover { background: var(--hover); color: var(--accent); }
.view-tree-fold:focus-visible, .view-tree-copy:focus-visible, .view-tree-search:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }
.view-tree-code { flex: 1 1 auto; min-width: 0; overflow-wrap: anywhere; }
.view-tree-punct { color: var(--ink-soft); }
.view-tree-tag { color: var(--hue, var(--accent)); font-weight: 600; }
.view-tree-attr { margin-left: 5px; color: var(--ink-soft); }
.view-tree-value { color: var(--series-7); }
.view-tree-text { color: var(--ink); white-space: pre-wrap; }
.view-tree-copy { flex: none; margin: 0 0 0 8px; padding: 1px 6px; border: 1px solid transparent; border-radius: 4px; background: none; color: var(--ink-soft); font: inherit; font-size: 12px; line-height: 1.5; white-space: nowrap; cursor: pointer; }
.view-tree-copy:hover { border-color: var(--line); background: var(--hover); color: var(--ink); }
.view-tree-copy.done { color: var(--accent); }
.view-tree-copy.failed { color: var(--danger); }
.view-tree-problem { display: grid; gap: 8px; }
.view-tree-problem p { margin: 0; color: var(--danger); }
.view-tree-raw { margin: 0; max-height: 360px; padding: 10px 12px; border: 1px solid var(--line); border-radius: var(--radius); background: var(--paper); color: var(--ink); font: inherit; white-space: pre-wrap; overflow: auto; overflow-wrap: anywhere; }
@keyframes view-tree-open { from { opacity: 0; transform: translateY(-3px); } }
@media (prefers-reduced-motion: reduce) { .view-tree-row { animation: none; } }
</style>
