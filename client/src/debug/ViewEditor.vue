<script>
// The editor of a screen's XML, standing beside the screen itself (on a phone over it): the changes being written, the whole
// screen with who wrote what, what differs from what the apps have, and who changed what before. What it does is in
// view-editing.js; here are its parts and its keys.
import { computed, onBeforeUnmount, onMounted, ref, shallowRef, watch } from 'vue'

import { registerUnsaved } from '../forms/leaving.js'
import { device } from '../shared/device.js'
import { givenForLife } from '../shared/for-life.js'
import { fieldsOf } from '../shared/exchange.js'
import { formatMoment } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { walk } from '../views/xml.js'
import { CHANGES, withChange } from './own-change.js'
import { useViewEditing } from './view-editing.js'
import ViewDifference from './ViewDifference.vue'
import ViewHistory from './ViewHistory.vue'
import { withoutMarks, writersOf } from './view-marks.js'
import { anchorsOf, nodeAt, readViewTree } from './view-tree.js'
import ViewTree from './ViewTree.vue'
import WriterMark from './WriterMark.vue'
import { modelAt, wordsAt } from './xml-words.js'
import XmlText from './XmlText.vue'

const PAGES = [
  { key: 'write', label: 'Changes' },
  { key: 'whole', label: 'Whole screen' },
  { key: 'compare', label: 'Compare' },
  { key: 'history', label: 'History' },
]
const EXAMPLE = '<field name="..." position="after">\n    <field name="..."/>\n</field>'

// The fields of the models one writes about, asked for when they are first needed.
function useKnownFields() {
  const known = shallowRef({})
  const asked = new Set()
  const ask = async (model) => {
    const fields = await fieldsOf(model).catch(() => []) // nothing is offered then
    known.value = { ...known.value, [model]: fields }
  }
  return (model) => {
    if (model && !asked.has(model)) {
      asked.add(model)
      ask(model)
    }
    return known.value[model] || null
  }
}

export default {
  name: 'ViewEditor',
  components: { ViewDifference, ViewHistory, ViewTree, WriterMark, XmlText },

  props: {
    screen: { type: Object, required: true }, // { model, view_type, view_id }
    broken: { type: Number, default: 0 }, // goes up when the screen could not be drawn while it was tried
  },

  emits: ['close'],

  setup(props, { emit, expose }) {
    const { screen } = givenForLife(props, 'screen') // another one is another editor (App.vue)
    const editing = useViewEditing(screen)
    const { state, write } = editing
    const page = ref('write')
    const text = ref(null) // XmlText
    const away = ref(false) // on a phone: down at the bottom, the screen in sight
    const picked = ref('')
    // Into the text, at a letter of it.
    const goTo = (at) => {
      page.value = 'write'
      return text.value ? text.value.goToPlace(at) : undefined
    }
    onMounted(async () => {
      await editing.load()
      goTo(0)
    })
    onBeforeUnmount(registerUnsaved(editing.isDirty, editing.save, true))
    watch(() => props.broken, editing.notDrawn)

    const tree = computed(() => readViewTree(state.whole).root)
    const known = useKnownFields()
    let anchors = null
    watch(tree, () => (anchors = null))
    const offer = (place) => {
      if (place.attribute === 'expr' && !anchors && tree.value) {
        anchors = anchorsOf(tree.value)
      }
      return wordsAt(place, { fields: known(modelAt(place, screen.model, known)) || [], anchors: anchors || [] })
    }
    const goToFault = (fault) => {
      page.value = 'write'
      return text.value.goTo(fault.line, fault.column)
    }
    const chosen = computed(() => (picked.value && tree.value ? nodeAt(tree.value, picked.value) : null))
    const change = (how) => {
      const made = withChange(state.text, tree.value, picked.value, how)
      picked.value = ''
      write(made.text)
      return goTo(made.caret)
    }
    const restore = (arch) => {
      write(arch)
      return goTo(0)
    }
    const close = async () => {
      const ended = await editing.end()
      if (ended) {
        emit('close')
      }
      return ended
    }
    expose({ close })
    const apps = computed(() => {
      const seen = new Map()
      for (const node of tree.value ? [tree.value, ...walk(tree.value)] : []) {
        writersOf(node.marks, state.views).forEach((writer) => seen.set(writer.own ? 'own' : writer.app, writer))
      }
      return [...seen.values()]
    })
    const status = computed(() => {
      if (state.saving || state.trying) {
        return { kind: 'busy', text: state.saving ? t('Saving...') : t('Trying it...') }
      }
      if (state.faults.length) {
        return { kind: 'wrong', text: state.faults.length === 1 ? t('One thing is wrong') : t('{0} things are wrong', state.faults.length) }
      }
      if (!editing.isDirty()) {
        return { kind: '', text: state.kept ? t('Everybody has the screen like this') : t('As the apps have it') }
      }
      if (state.problem) {
        return { kind: '', text: t('Not saved') }
      }
      return { kind: 'fits', text: state.waits ? t('It fits, and is not saved') : t('It fits: you see it, nobody else does yet') }
    })
    return { t, CHANGES, EXAMPLE, PAGES, apps, away, change, chosen, close, device, editing, formatMoment, goToFault, offer, page, picked, restore, state, status, text, tree, withoutMarks, write }
  },
}
</script>

<template>
  <section class="view-editor" :class="{away: device.phone && away}" role="region" :aria-label="t('Change this screen')">
    <header class="editor-head">
      <div class="editor-title"><h2>{{ screen.view_type === 'search' ? t('Change the search') : t('Change this screen') }}</h2><small class="muted">{{ state.name || t('made from the fields') }} · {{ screen.model }} · {{ state.type || screen.view_type }}</small></div>
      <button v-if="device.phone" class="btn" type="button" @click="away = !away">{{ away ? t('Back to the XML') : t('See the screen') }}</button>
      <button class="tag-x" type="button" :aria-label="t('Close')" @click="close">×</button>
    </header>
    <p v-if="state.loading" class="editor-note muted">{{ t('Cooking...') }}</p>
    <p v-else-if="state.refused" class="editor-note muted">{{ t('Not available') }}</p>
    <template v-else>
      <div class="editor-tabs tabs" role="tablist">
        <button v-for="one in PAGES" :key="one.key" class="tab" :class="{on: page === one.key}" type="button" role="tab" :aria-selected="page === one.key" @click="page = one.key">{{ t(one.label) }}</button>
      </div>
      <div v-if="state.meanwhile" class="editor-meanwhile" role="alert"><span>{{ t('{0} changed this screen while you were writing. Your text is still here; saving puts it in place of theirs, which stays in the history.', state.meanwhile.who || t('Somebody')) }}</span><button class="btn quiet" type="button" @click="editing.takeTheirs()">{{ t('Take theirs') }}</button></div>
      <div v-show="page === 'write'" class="editor-page editor-writing">
        <XmlText ref="text" :text="state.text" :faults="state.faults" :busy="state.saving" :offer="offer" @write="write" @save="editing.save()" />
        <div v-if="!state.text" class="editor-empty"><p>{{ t('Write what should be different. The apps\' own XML stays as it is, and their updates go on arriving.') }}</p><pre>{{ EXAMPLE }}</pre><button class="btn" type="button" @click="page = 'whole'">{{ t('Point at a part of the screen') }}</button></div>
        <ul v-if="state.faults.length" class="editor-faults" role="alert"><li v-for="(fault, at) in state.faults" :key="at"><button type="button" @click="goToFault(fault)"><b>{{ t('Line {0}', fault.line) }}</b> {{ fault.why }}</button></li></ul>
      </div>
      <div v-if="page === 'whole'" class="editor-page">
        <p class="editor-apps"><span class="muted">{{ t('Written by') }}</span><WriterMark v-for="writer in apps" :key="writer.own ? 'own' : writer.app" :writer="writer" /></p>
        <ViewTree :arch="state.whole" :views="state.views" :picked="picked" @pick="picked = picked === $event ? '' : $event" />
        <div v-if="chosen" class="editor-choice" role="group" :aria-label="t('Change')"><span><code>&lt;{{ chosen.tag }}{{ chosen.attrs.name ? ` name="${chosen.attrs.name}"` : '' }}&gt;</code></span><button v-for="one in CHANGES" :key="one.key" class="btn quiet" type="button" @click="change(one.key)">{{ t(one.label) }}</button></div>
      </div>
      <div v-if="page === 'compare'" class="editor-page"><ViewDifference :before="withoutMarks(state.shipped)" :now="withoutMarks(state.whole)" :same="t('Nothing differs from what the apps have.')" /></div>
      <div v-if="page === 'history'" class="editor-page"><ViewHistory :history="state.history" :kept="state.kept" @restore="restore" /></div>
      <p v-if="state.problem" class="editor-problem" role="alert">{{ state.problem }}</p>
      <p v-if="state.waits" class="editor-waits"><span>{{ t('Something typed in the screen is not saved, so it is not drawn anew yet.') }}</span><button class="btn quiet" type="button" @click="editing.showAnyway()">{{ t('Show it') }}</button></p>
      <footer class="editor-foot">
        <span class="editor-status" :class="status.kind" role="status">{{ status.text }}</span>
        <button v-if="state.kept" class="btn quiet" type="button" :disabled="state.saving" @click="editing.takeBack()">{{ t('Take all back') }}</button>
        <button class="btn primary" type="button" :disabled="!editing.canSave()" @click="editing.save()">{{ t('Save for everybody') }}</button>
      </footer>
      <p id="xml-help" class="editor-help">{{ t('Ctrl+S saves. Ctrl+Space offers what may stand here. Escape and then Tab leaves the text.') }}</p>
    </template>
  </section>
</template>
