<script>
// What can be put on a printed document: a fact, a text, a table, words of one's own, totals, a group, and every field of the records
// that is not on it yet. It is dragged to its place, or clicked, which puts it after what is picked.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { foundFields } from '../kit/known-words.js'
import { useSide } from '../kit/own-side.js'
import FieldChoice from './FieldChoice.vue'
import { newName } from './changes.js'
import { pictureFor } from './fields.js'
import { isPrinted, siteOnPaper } from './paper.js'
import { fieldsOn, parentsOf } from './places.js'

export default {
  name: 'AddToPaper',
  components: { FieldChoice, PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    // The first three ask which field; the others are there at once.
    const PIECES = [
      { kind: 'fact', icon: 'tag', words: t('Fact'), element: () => ({ tag: 'field' }) },
      { kind: 'text', icon: 'text', words: t('Text'), element: () => ({ tag: 'field' }) },
      { kind: 'table', icon: 'bars', words: t('Table'), element: () => ({ tag: 'field', columns: [] }) },
      { icon: 'words', words: t('Words'), element: () => ({ tag: 'p', name: newName(), text: t('Write your words here.') }) },
      { icon: 'number', words: t('Totals'), element: () => ({ tag: 'group', name: newName(), kind: 'totals' }) },
      { icon: 'pairs', words: t('New group'), element: () => ({ tag: 'group', name: newName(), kind: 'facts' }) },
    ]
    const asking = ref(null) // which kind of field is asked for, and where it was let go: { kind, where, at }
    const begin = (piece, where = '', at = null) => (piece.kind ? (asking.value = { kind: piece.kind, where, at }) : screen.add(piece.element(), where, at))
    const add = (element) => {
      const { kind, where, at } = asking.value
      asking.value = null
      if (kind === 'text' && !at) {
        const site = siteOnPaper(screen.arch, parentsOf(screen.arch), screen.pickedNode(), screen.asNode(element), true)
        screen.add(element, site.where, screen.homeOf(site.at))
      } else {
        screen.add(element, where, at)
      }
    }
    const find = ref('')
    const fields = computed(() => {
      const there = fieldsOn(screen.arch)
      return foundFields(find.value, Object.values(screen.fields).filter((field) => isPrinted(field) && field.type !== 'one2many' && !there.has(field.name)))
    })
    const take = (event, element, name, put) => takeUp(event, screen.dragNew(element, name, put))
    return { screen, PIECES, asking, begin, add, find, fields, take, pictureFor, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Parts')">
    <div class="st-tiles"><button v-for="piece in PIECES" :key="piece.icon" type="button" class="st-choice" @pointerdown="take($event, piece.element(), piece.words, (where, at) => begin(piece, where, at))" @click="begin(piece)"><StudioIcon :name="piece.icon" />{{ piece.words }}</button></div>
  </PanelPart>
  <FieldChoice v-if="asking" :kind="asking.kind" @close="asking = null" @done="add" />
  <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
  <p v-if="!fields.length" class="st-hint">{{ find ? t('No field is called that.') : t('Every field is on it.') }}</p>
  <PanelPart v-else :title="t('Fields that are not on it yet')">
    <button v-for="field in fields" :key="field.name" type="button" class="st-choice" :title="field.help || ''" @pointerdown="take($event, {tag: 'field', name: field.name}, field.label)" @click="screen.add({tag: 'field', name: field.name})"><StudioIcon :name="pictureFor(field)" />{{ field.label }}</button>
  </PanelPart>
</template>
