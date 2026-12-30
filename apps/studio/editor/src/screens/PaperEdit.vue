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
import { useSide } from '../kit/own-side.js'
import DropDocument from './DropDocument.vue'
import PrintRules from './PrintRules.vue'
import { useChoosing } from './choosing.js'
import { hiddenBy, isAbout, moved, rolesAt, withAttribute, withRoles } from './changes.js'
import { MOST_COLUMNS, MOST_LETTERS, childrenOf, isAmount, isPrinted, listOf, rulesWords, siteOnPaper } from './paper.js'
import { printedAs, printingOf, takenOff } from './paperchanges.js'
import { holdsIn, isTable, keyOf, movable, nodeAt, parentsOf } from './places.js'

export default {
  name: 'PaperEdit',
  components: { DropDocument, PanelPart, PanelPick, PanelRoles, PanelSwitch, PanelText, PickList, PrintRules, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const { documents } = screen
    const { head, choose } = useChoosing()
    const node = computed(() => screen.pickedNode())
    const tag = computed(() => node.value.tag)
    const kind = computed(() => documents.kindOf(node.value))
    const parents = computed(() => parentsOf(screen.arch))
    // What the picked part stands in, to go on to: a list is only the table's inside.
    const holder = computed(() => {
      const above = parents.value.get(node.value)
      return above?.tag === 'list' ? parents.value.get(above) : above || null
    })
    const isColumn = computed(() => Boolean(holder.value) && isTable(holder.value))
    const isAlone = computed(() => tag.value === 'field' && !isTable(node.value) && holder.value?.tag === 'document')
    const field = computed(() => (tag.value === 'field' ? documents.fieldOf(node.value) : null))

    const change = (next, key = '') => {
      const { picked } = screen
      return screen.change((changes) => next(changes, picked), key && `${key} ${keyOf(picked)}`)
    }
    const shippedOf = (attribute) => (!screen.picked.added && nodeAt(screen.shipped, screen.picked)?.attrs[attribute]) || ''
    const set = (attribute, value) => {
      const shipped = shippedOf(attribute)
      return change((changes, picked) => withAttribute(changes, picked, attribute, value, shipped), attribute)
    }
    // A document without a name could not be found in the Print menu.
    const setName = (name) => (tag.value !== 'document' || name.trim()) && set('string', name)

    // What an app decides after Studio is not asked here: a change of it would not be seen.
    const later = computed(() => screen.decidedAt(screen.picked))
    const isOpen = (thing) => !later.value.has(thing) && !later.value.has('gone')
    const printing = computed(() => printingOf(screen.homes, screen.picked, screen.shipped))
    const setWords = (words) => words.trim() && change((changes, picked) => printedAs(changes, picked, { words }, screen.shipped), 'say')
    const isRuled = computed(() => isOpen('look') && tag.value !== 'document' && !isColumn.value && holder.value?.tag !== 'title')
    const isChoosing = ref(false)
    const setRules = (rules) => {
      isChoosing.value = false
      change((changes, picked) => printedAs(changes, picked, { rules }, screen.shipped))
    }
    const when = computed(() => (printing.value.rules.length ? t('Only when {0}.', rulesWords(printing.value.rules, screen.fields)) : t('Always.')))

    // How paper can write such a value.
    const ways = computed(() => {
      const of = isOpen('look') && !isTable(node.value) && field.value
      if (of && isAmount(of)) {
        return [['', t('A number')], ['monetary', t('An amount of money')]]
      }
      return of && of.type === 'datetime' ? [['', t('Day and time')], ['date', t('The day alone')]] : []
    })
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

    // The columns of the table that is picked, or that a picked column stands in.
    const table = computed(() => (isColumn.value ? holder.value : node.value && isTable(node.value) ? node.value : null))
    const find = ref('')
    const more = computed(() => {
      const there = childrenOf(listOf(table.value), 'field').map((column) => column.attrs.name)
      const { inverse } = screen.fields[table.value.attrs.name] || {}
      return there.length >= MOST_COLUMNS ? [] : foundFields(find.value, Object.values(documents.fieldsIn(table.value)).filter((one) => isPrinted(one) && !isMany(one) && one.name !== inverse && !there.includes(one.name)))
    })
    const addColumn = (name, where, at) => screen.add({ tag: 'field', name }, where, at)
    const putColumn = (name) => {
      const site = siteOnPaper(screen.arch, parents.value, node.value, { into: listOf(table.value) })
      addColumn(name, site.where, screen.homeOf(site.at))
    }
    const takeColumn = (event, one) => takeUp(event, screen.dragNew({ tag: 'field', name: one.name, into: listOf(table.value) }, one.label, (where, at) => addColumn(one.name, where, at)))

    const isLast = computed(() => isColumn.value && childrenOf(listOf(holder.value), 'field').length === 1)
    const takeOff = () => {
      change((changes, picked) => takenOff(changes, picked, screen.shipped))
      screen.picked = null
    }
    const isDropping = ref(false)
    watch(
      () => screen.picked,
      () => {
        find.value = ''
        isChoosing.value = false
      },
    )
    const off = computed(() => hiddenBy(screen.homes))
    const touched = computed(() => screen.homes.some((one) => isAbout(one, screen.picked)))
    return { screen, documents, head, choose, node, tag, kind, holder, isColumn, isAlone, field, set, setName, isOpen, printing, setWords, isRuled, isChoosing, setRules, when, ways, contacts, addressees, asksRoles, roles, setRoles, beside, isInRow, step, table, find, more, putColumn, takeColumn, isLast, takeOff, isDropping, off, touched, keyOf, MOST_LETTERS, t }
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
    <PanelText v-if="tag === 'p' && isOpen('look')" :label="t('The words')" :model-value="printing.words" long :most="MOST_LETTERS" :hint="t('They are printed as you write them, for customers of every language.')" @update:model-value="setWords" />
    <PanelText v-if="['document', 'title', 'field'].includes(tag) && !(table && !isColumn) && isOpen('string')" :label="{document: t('What it is called'), title: t('The word before it')}[tag] || t('Label')" :model-value="node.attrs.string || ''" :placeholder="field ? field.label : ''" :most="80" @update:model-value="setName" />
    <PanelSwitch v-if="isAlone && isOpen('look')" :model-value="!node.attrs.nolabel" :label="t('With its heading')" @update:model-value="set('nolabel', $event ? '' : '1')" />
    <PanelPick v-if="ways.length" :label="t('Written as')" :model-value="node.attrs.widget || ''" :choices="ways" listed @update:model-value="set('widget', $event)" />
    <PanelPick v-if="tag === 'document' && contacts.length && isOpen('look')" :label="t('Written to')" :model-value="node.attrs.address || ''" :choices="addressees" listed :hint="t('Their address stands at the right, where the window of an envelope is, and it is printed in their language.')" @update:model-value="set('address', $event)" />
    <PanelPart v-if="table" :title="t('More columns')" :folded="isColumn">
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')"></label>
      <p v-if="!more.length" class="st-hint">{{ find ? t('No field is called that.') : t('No more columns fit.') }}</p>
      <button v-for="one in more" :key="one.name" type="button" class="st-choice" @pointerdown="takeColumn($event, one)" @click="putColumn(one.name)"><StudioIcon name="plus" />{{ one.label }}</button>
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
  <button v-if="documents.current?.own && (!node || tag === 'document')" type="button" class="st-button st-drop" @click="isDropping = true"><StudioIcon name="trash" />{{ t('Delete this document...') }}</button>
  <DropDocument v-if="isDropping" @close="isDropping = false" />
</template>
