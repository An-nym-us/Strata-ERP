<script>
// What can be put on a printed document: a fact, a text, a table, words of one's own, totals, a group, codes to scan, a line, and every field
// of the records that is not on it yet. It is dragged to its place, or clicked, which puts it after what is picked.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { foundFields } from '../kit/known-words.js'
import { useSide } from '../kit/own-side.js'
import FieldChoice from './FieldChoice.vue'
import LinkedFields from './LinkedFields.vue'
import { newName } from './changes.js'
import { pictureFor } from './fields.js'
import { isLink, useLinked, withLabels } from './linked.js'
import { isPrinted, siteOnPaper } from './paper.js'
import { fieldsOn, parentsOf } from './places.js'

// The pieces there are. Those with a `kind` ask which field; the others are there at once. `code`: what the field is drawn as; `large`:
// whether it needs a sheet of its own and has no room on a label.
const piecesNow = () => [
  { kind: 'fact', icon: 'tag', words: t('Fact'), element: () => ({ tag: 'field' }) },
  { kind: 'text', icon: 'text', words: t('Text'), element: () => ({ tag: 'field' }) },
  { kind: 'table', icon: 'bars', words: t('Table'), large: true, element: () => ({ tag: 'field', columns: [] }) },
  { icon: 'words', words: t('Words'), element: () => ({ tag: 'p', name: newName(), text: t('Write your words here.') }) },
  { icon: 'number', words: t('Totals'), large: true, element: () => ({ tag: 'group', name: newName(), kind: 'totals' }) },
  { icon: 'pairs', words: t('New group'), element: () => ({ tag: 'group', name: newName(), kind: 'facts' }) },
  { icon: 'size', words: t('Heading'), element: () => ({ tag: 'p', name: newName(), text: t('New heading'), as: 'h2' }) },
  { icon: 'dots', words: t('Points'), element: () => ({ tag: 'p', name: newName(), text: t('Write your first point here.\nAnd the second one here.'), as: 'ul' }) },
  { kind: 'barcode', icon: 'barcode', words: t('Barcode'), element: () => ({ tag: 'field', code: 'barcode' }) },
  { kind: 'qrcode', icon: 'qrcode', words: t('QR code'), element: () => ({ tag: 'field', code: 'qrcode' }) },
  { icon: 'line', words: t('Line'), element: () => ({ tag: 'hr', name: newName() }) },
  { icon: 'copy', words: t('New page'), large: true, element: () => ({ tag: 'pagebreak', name: newName() }) },
]
const ALONE = ['text', 'barcode', 'qrcode'] // these stand by themselves, and not in a group

export default {
  name: 'AddToPaper',
  components: { FieldChoice, LinkedFields, PanelPart, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const PIECES = piecesNow().filter((piece) => !piece.large || !screen.arch.attrs.labels)
    const asking = ref(null) // which kind of field is asked for, and where it was let go: { kind, where, at }
    const begin = (piece, where = '', at = null) => (piece.kind ? (asking.value = { kind: piece.kind, where, at }) : screen.add(piece.element(), where, at))
    const add = (element) => {
      const { kind, where, at } = asking.value
      asking.value = null
      const more = ['barcode', 'qrcode'].includes(kind) ? { widget: kind } : {}
      if (ALONE.includes(kind) && !at) {
        const site = siteOnPaper(screen.arch, parentsOf(screen.arch), screen.pickedNode(), screen.asNode(element), true)
        screen.add(element, site.where, screen.homeOf(site.at), more)
      } else {
        screen.add(element, where, at, more)
      }
    }
    const find = ref('')
    const there = computed(() => fieldsOn(screen.arch))
    const fits = (field) => isPrinted(field) && field.type !== 'one2many'
    const fields = computed(() => foundFields(find.value, Object.values(screen.fields).filter((field) => fits(field) && !there.value.has(field.name))))
    const links = computed(() => Object.values(screen.fields).filter((field) => fits(field) && isLink(field)))
    const linked = useLinked(() => links.value, find, (field) => !there.value.has(field.name))
    const fieldPart = (field) => withLabels({ tag: 'field', name: field.name }, [field])
    const addField = (field) => screen.add(fieldPart(field))
    const take = (event, element, name, put) => takeUp(event, screen.dragNew(element, name, put))
    return { screen, PIECES, asking, begin, add, find, fields, links, linked, fieldPart, addField, take, pictureFor, t }
  },
}
</script>

<template>
  <PanelPart :title="t('Parts')">
    <div class="st-tiles"><button v-for="piece in PIECES" :key="piece.icon" type="button" class="st-choice" @pointerdown="take($event, piece.element(), piece.words, (where, at) => begin(piece, where, at))" @click="begin(piece)"><StudioIcon :name="piece.icon" />{{ piece.words }}</button></div>
  </PanelPart>
  <FieldChoice v-if="asking" :kind="asking.kind" @close="asking = null" @done="add" />
  <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
  <p v-if="!linked.into && !fields.length && !(find && linked.found.length)" class="st-hint">{{ find ? t('No field is called that.') : t('Every field is on it.') }}</p>
  <PanelPart v-if="linked.into || fields.length || (find ? linked.found : links).length" :title="linked.into ? t('Fields of a linked record') : t('Fields that are not on it yet')">
    <template v-if="!linked.into"><button v-for="field in fields" :key="field.name" type="button" class="st-choice" :title="field.help || ''" @pointerdown="take($event, {tag: 'field', name: field.name}, field.label)" @click="screen.add({tag: 'field', name: field.name})"><StudioIcon :name="pictureFor(field)" />{{ field.label }}</button></template>
    <LinkedFields :linked="linked" :links="find ? [] : links" @choose="addField" @take="({event, field}) => take(event, fieldPart(field), field.called)" />
  </PanelPart>
</template>
