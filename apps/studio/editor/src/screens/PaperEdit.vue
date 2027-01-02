<script>
// The panel for the part of a printed document that is picked.
import { computed, ref, watch } from 'vue'

import { isMany } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import PickList from '../kit/PickList.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { foundFields } from '../kit/known-words.js'
import DropDocument from './DropDocument.vue'
import LinkedFields from './LinkedFields.vue'
import NewDocument from './NewDocument.vue'
import PaperLines from './PaperLines.vue'
import PaperLooks from './PaperLooks.vue'
import PaperSheet from './PaperSheet.vue'
import PaperWords from './PaperWords.vue'
import PrintRules from './PrintRules.vue'
import { useChoosing } from './choosing.js'
import { canBeCode } from './codes.js'
import { hiddenBy, isAbout, moved, rolesAt, withRoles } from './changes.js'
import { isLink, useLinked, withLabels } from './linked.js'
import { MOST_COLUMNS, childrenOf, isAmount, isPath, isPrinted, listOf, rulesWords, siteOnPaper } from './paper.js'
import { printedAs, printingOf, takenOff } from './paperchanges.js'
import { usePaperPart } from './paperpart.js'
import { codeOf, holdsIn, isTable, keyOf, movable } from './places.js'
import { WORDED, retyped } from './runs.js'

// How a value can be written on paper, for the part that is picked.
function useWays({ screen, node, field, holder, isColumn, isLabels, change, withSet, isOpen }) {
  const ways = computed(() => {
    const of = isOpen('look') && !isTable(node.value) && !isPath(node.value.attrs.name || '') && field.value
    if (of && isAmount(of)) {
      return [['', t('A number')], ['monetary', t('An amount of money')]]
    }
    return of && of.type === 'datetime' ? [['', t('Day and time')], ['date', t('The day alone')]] : []
  })
  // A text or a whole number can be drawn as a code, where that has a place; bars stand in a title and a table as well, but in no title of
  // a label.
  const isCodable = computed(() => isOpen('look') && Boolean(field.value) && !isTable(node.value) && canBeCode(field.value) && !(isLabels.value && holder.value?.tag === 'title'))
  const isInGroup = computed(() => holder.value?.tag === 'group')
  const codes = computed(() => {
    const square = holder.value?.tag === 'document' && !isColumn.value ? [['qrcode', t('A QR code')]] : []
    return isCodable.value && !isInGroup.value ? [...(ways.value.length ? [] : [['', t('As words')]]), ['barcode', t('A barcode')], ...square] : []
  })
  const noCode = computed(() => (isCodable.value && isInGroup.value ? t('A barcode stands by itself, in a title or in a table. Take it out of its group first.') : ''))
  // How large a QR code is means nothing for anything else.
  const write = (way) =>
    change((changes, picked) => {
      const isSquareNoMore = codeOf(screen.pickedNode()) === 'qrcode' && way !== 'qrcode'
      const list = isSquareNoMore ? ['width', 'align'].reduce((left, attribute) => withSet(left, picked, attribute, ''), changes) : changes
      return withSet(list, picked, 'widget', way)
    }, 'widget')
  return { ways, codes, noCode, write }
}

// The columns that can be added to the table that is picked, or that a picked column stands in.
function useColumns({ screen, documents, node, holder, isColumn, parents }) {
  const table = computed(() => (isColumn.value ? holder.value : node.value && isTable(node.value) ? node.value : null))
  const find = ref('')
  const there = computed(() => childrenOf(listOf(table.value), 'field').map((column) => column.attrs.name))
  const isFree = computed(() => there.value.length < MOST_COLUMNS)
  const inLines = computed(() => {
    const { inverse } = screen.fields[table.value.attrs.name] || {}
    return Object.values(documents.fieldsIn(table.value)).filter((one) => isPrinted(one) && !isMany(one) && one.name !== inverse)
  })
  const more = computed(() => (isFree.value ? foundFields(find.value, inLines.value.filter((one) => !there.value.includes(one.name))) : []))
  const links = computed(() => (table.value && isFree.value ? inLines.value.filter(isLink) : []))
  const linked = useLinked(() => links.value, find, (field) => !there.value.includes(field.name))
  const columnOf = (field) => withLabels({ tag: 'field', name: field.name }, [field])
  const putField = (field) => {
    const site = siteOnPaper(screen.arch, parents.value, node.value, { into: listOf(table.value) })
    screen.add(columnOf(field), site.where, screen.homeOf(site.at))
  }
  const putColumn = (name) => putField({ name })
  const takeColumn = ({ event, field }) => takeUp(event, screen.dragNew({ tag: 'field', name: field.name, into: listOf(table.value) }, field.called || field.label, (where, at) => screen.add(columnOf(field), where, at)))
  const shownLinks = computed(() => (find.value ? [] : links.value))
  return { table, find, more, shownLinks, linked, putColumn, putField, takeColumn }
}

export default {
  name: 'PaperEdit',
  components: { DropDocument, LinkedFields, NewDocument, PanelPart, PanelPick, PanelRoles, PanelSwitch, PanelText, PaperLines, PaperLooks, PaperSheet, PaperWords, PickList, PrintRules, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const part = usePaperPart()
    const { screen, documents, node, tag, parents, holder, isColumn, isLabels, field, change, set, isOpen } = part
    const { head, choose } = useChoosing()
    const kind = computed(() => documents.kindOf(node.value))
    const isAlone = computed(() => tag.value === 'field' && !isTable(node.value) && holder.value?.tag === 'document')
    // A document without a name could not be found in the Print menu.
    const setName = (name) => (tag.value !== 'document' || name.trim()) && set('string', name)

    const printing = computed(() => printingOf(screen.homes, screen.picked, screen.shipped, documents.nameInWords))
    const setWords = (words) => words.trim() && change((changes, picked) => printedAs(changes, picked, { runs: retyped(printingOf(changes, picked, screen.shipped).runs, words, documents.nameInWords) }, screen.shipped), 'say')
    const isRuled = computed(() => isOpen('look') && tag.value !== 'document' && !isColumn.value && holder.value?.tag !== 'title')
    const isChoosing = ref(false)
    const setRules = (rules) => {
      isChoosing.value = false
      change((changes, picked) => printedAs(changes, picked, { rules }, screen.shipped))
    }
    const when = computed(() => (printing.value.rules.length ? t('Only when {0}.', rulesWords(printing.value.rules, screen.fields)) : t('Always.')))

    const { ways, codes, noCode, write } = useWays(part)
    const contacts = computed(() => Object.values(screen.fields).filter((one) => one.type === 'many2one' && one.model === 'res.partner').map((one) => [one.name, one.label]))
    const addressees = computed(() => [['', t('Nobody')], ...contacts.value])

    const asksRoles = computed(() => isOpen('roles') && !['document', 'title'].includes(tag.value))
    const roles = computed(() => rolesAt(screen.homes, screen.picked))
    const setRoles = (keys) => change((changes, picked) => withRoles(changes, picked, keys))

    // One place on or back among those beside it.
    const row = computed(() => (isOpen('place') && movable(parents.value, node.value, holdsIn(screen.arch)) ? parents.value.get(node.value).children.filter((child) => child.tag) : []))
    const beside = computed(() => {
      const at = row.value.indexOf(node.value)
      return { before: at > 0 ? row.value[at - 1] : null, after: at >= 0 ? row.value[at + 1] || null : null }
    })
    const isInRow = computed(() => holder.value && (isColumn.value || holder.value.tag === 'title' || (holder.value.tag === 'group' && holder.value.attrs.class !== 'totals')))
    const step = (where) => {
      const other = screen.homeOf(beside.value[where])
      change((changes, picked) => moved(changes, picked, where, other))
    }

    const { table, find, more, shownLinks, linked, putColumn, putField, takeColumn } = useColumns(part)
    const isLast = computed(() => isColumn.value && childrenOf(listOf(holder.value), 'field').length === 1)
    const takeOff = () => {
      change((changes, picked) => takenOff(changes, picked, screen.shipped))
      screen.picked = null
    }
    const isDropping = ref(false)
    const isCopying = ref(false)
    watch(
      () => screen.picked,
      () => {
        linked.back()
        isChoosing.value = false
      },
    )
    const off = computed(() => hiddenBy(screen.homes))
    const touched = computed(() => screen.homes.some((one) => isAbout(one, screen.picked)))
    return { table, find, more, shownLinks, linked, putColumn, putField, takeColumn, screen, documents, head, choose, node, tag, kind, holder, isColumn, isLabels, isAlone, field, set, setName, isOpen, printing, setWords, isRuled, isChoosing, setRules, when, ways, codes, noCode, write, contacts, addressees, asksRoles, roles, setRoles, beside, isInRow, step, isLast, takeOff, isDropping, isCopying, off, touched, keyOf, codeOf, isTable, WORDED, t }
  },
}
</script>

<template>
  <template v-if="!node">
    <div class="st-empty" :class="{short: off.length}"><StudioIcon name="words" :size="34" /><b>{{ t('Nothing picked yet') }}</b>
      <p>{{ t('Click something to change it, or drag it to another place.') }}</p></div>
    <PickList :things="screen.standing()" @pick="choose(() => screen.pick($event.node))" />
    <PanelPart v-if="off.length" :title="t('Taken off')"><p class="st-hint">{{ t('These are not printed. Choose one to put it back.') }}</p>
      <button v-for="home in off" :key="keyOf(home)" type="button" class="st-choice" @click="screen.putBack(home)"><StudioIcon name="undo" />{{ screen.nameAt(home) }}</button></PanelPart>
  </template>
  <template v-else>
    <header ref="head" class="st-head" tabindex="-1"><StudioIcon :name="kind.icon" :size="20" /><b>{{ screen.nameNow(screen.picked) }}</b><span class="st-kind">{{ kind.name }}</span></header>
    <button v-if="holder" type="button" class="quiet st-button st-within" @click="screen.pick(holder)"><StudioIcon name="up" :size="13" />{{ holder.tag === 'document' ? t('Whole document') : t('It stands in: {0}', documents.nameOf(holder)) }}</button>
    <p v-if="touched" class="st-hint"><i class="st-mark" />{{ t('Changed in Studio') }}</p>
    <p v-for="line in screen.decidedLines(screen.picked)" :key="line.app" class="st-later"><StudioIcon name="lock" :size="15" /><span>{{ t('{0} decides this after Studio: {1}. A change of it here would not be seen.', line.app, line.words) }}</span></p>
    <PaperWords v-if="WORDED.includes(tag) && isOpen('look')" :printing="printing" @typed="setWords" />
    <PanelText v-if="['document', 'title', 'field'].includes(tag) && !(table && !isColumn) && isOpen('string')" :label="{document: t('What it is called'), title: t('The word before it')}[tag] || t('Label')" :model-value="node.attrs.string || ''" :placeholder="field ? field.label : ''" :most="80" @update:model-value="setName" />
    <PanelSwitch v-if="isAlone && isLabels && !codeOf(node) && isOpen('look')" :model-value="node.attrs.class === 'large'" :label="t('In large letters')" @update:model-value="set('class', $event ? 'large' : '')" />
    <PanelSwitch v-if="isAlone && !isLabels && isOpen('look')" :model-value="!node.attrs.nolabel" :label="t('With its heading')" @update:model-value="set('nolabel', $event ? '' : '1')" />
    <PanelPick v-if="ways.length || codes.length" :label="t('Written as')" :model-value="node.attrs.widget || ''" :choices="ways.concat(codes)" listed @update:model-value="write" />
    <p v-if="noCode" class="st-hint">{{ noCode }}</p>
    <PaperLooks v-if="isOpen('look') && !isTable(node)" />
    <PanelPick v-if="tag === 'document' && !isLabels && contacts.length && isOpen('look')" :label="t('Written to')" :model-value="node.attrs.address || ''" :choices="addressees" listed :hint="t('Their address stands at the right, where the window of an envelope is, and it is printed in their language.')" @update:model-value="set('address', $event)" />
    <PaperSheet v-if="tag === 'document'" />
    <PaperLines v-if="isTable(node) && isOpen('inside')" />
    <PanelPart v-if="table" :title="t('More columns')" :folded="isColumn">
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
      <template v-if="!linked.into">
        <p v-if="!more.length && !shownLinks.length && !linked.found.length" class="st-hint">{{ find ? t('No field is called that.') : t('No more columns fit.') }}</p>
        <button v-for="one in more" :key="one.name" type="button" class="st-choice" @pointerdown="takeColumn({event: $event, field: one})" @click="putColumn(one.name)"><StudioIcon name="plus" />{{ one.label }}</button>
      </template>
      <LinkedFields :linked="linked" :links="shownLinks" @choose="putField" @take="takeColumn" />
    </PanelPart>
    <PanelPart v-if="isRuled" :title="t('When it is printed')">
      <p class="st-deed">{{ when }}</p>
      <button type="button" class="st-button" @click="isChoosing = true"><StudioIcon name="choice" />{{ t('Choose when...') }}</button>
    </PanelPart>
    <PrintRules v-if="isChoosing" :rules="printing.rules" @close="isChoosing = false" @done="setRules" />
    <PanelPart v-if="asksRoles" :title="t('Who gets it on paper')">
      <p v-if="screen.areGone(roles)" class="st-warning">{{ t('The roles this was kept to are not there any more, so nobody gets it on paper. Choose others, or take them off.') }}</p>
      <PanelRoles :model-value="roles" :roles="screen.roles" :hint="t('Everybody who prints it and may see it. If you add roles, it is only on the paper of those of them who have one of the roles.')" @update:model-value="setRoles" />
    </PanelPart>
    <footer v-if="tag !== 'document'" class="st-acts">
      <button type="button" class="st-button" :disabled="!beside.before" @click="step('before')"><StudioIcon :name="isInRow ? 'back' : 'up'" />{{ isInRow ? t('Further to the front') : t('Up') }}</button>
      <button type="button" class="st-button" :disabled="!beside.after" @click="step('after')"><StudioIcon :name="isInRow ? 'on' : 'down'" />{{ isInRow ? t('Further back') : t('Down') }}</button>
      <button type="button" class="st-button" :disabled="isLast" :title="isLast ? t('A table needs one column. Take the whole table off instead.') : ''" @click="takeOff"><StudioIcon name="trash" />{{ t('Take it off') }}</button>
      <button v-if="touched && !screen.picked.added" type="button" class="st-button" @click="screen.putBack()"><StudioIcon name="undo" />{{ t('Put it back') }}</button>
    </footer>
  </template>
  <template v-if="documents.current && (!node || tag === 'document')">
    <button v-if="!documents.isOfWindow" type="button" class="st-button" @click="isCopying = true"><StudioIcon name="copy" />{{ t('Copy this document...') }}</button>
    <button v-if="documents.current.own" type="button" class="st-button st-drop" @click="isDropping = true"><StudioIcon name="trash" />{{ t('Delete this document...') }}</button>
  </template>
  <NewDocument v-if="isCopying" :of="documents.current.name" @close="isCopying = false" />
  <DropDocument v-if="isDropping" @close="isDropping = false" />
</template>
