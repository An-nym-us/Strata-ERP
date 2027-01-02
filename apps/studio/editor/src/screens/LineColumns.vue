<script>
// The columns of the lines in the table that is picked on a form: dragged into order, shown and hidden, and new ones put in; and what
// people can do with the lines. Of a column that is picked, whether people may switch it on and off, and the way back to its table.
import { computed, ref, watch } from 'vue'

import { ofOneCompany } from '@client/search/conditions.js'
import { firstMenuOf, state } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { takeUp } from '../kit/dragging.js'
import { useLines } from '../kit/dragging-lines.js'
import { foundFields } from '../kit/known-words.js'
import { useSide } from '../kit/own-side.js'
import { appSays, canBeDone, isHidden, stateOf, valueOf, withColumnShown, withDeed, withYes } from './at-times.js'
import { moved, withAttribute } from './changes.js'
import { useChoosing } from './choosing.js'
import { isKept, pictureFor } from './fields.js'
import { homesIn } from './homes.js'
import { isOpen, shippedOf } from './naming.js'
import { keyOf, parentsOf } from './places.js'
import { INNER } from './rules.js'
import RowOrder from './RowOrder.vue'

const KINDS = ['char', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one'] // of fields that make a column

// The table that is picked, or that the picked column or button is in, with its parts as they are wanted now: { home, columns: homes, list: the
// home of the list, null for a table that shows another model's }. Null where neither is picked.
function useTable(screen) {
  const home = computed(() => {
    const [{ picked }, node] = [screen, screen.pickedNode()]
    if (screen.kind !== 'form' || !node || !picked.lines) {
      const field = screen.kind === 'form' && screen.fieldOf(node)
      return field && field.type === 'one2many' && !field.file ? picked : null
    }
    const parents = parentsOf(screen.arch)
    let holder = parents.get(node)
    while (holder && holder.tag !== 'field') { // a button may be in the bar over the lines
      holder = parents.get(holder)
    }
    return screen.homeOf(holder)
  })
  return computed(() => {
    if (!home.value) {
      return null
    }
    const { inverse } = screen.fields[home.value.name]
    const parts = homesIn(screen.shipped, screen.wanted(), home.value).filter((one) => one.lines === home.value.name)
    // The client draws neither the link back to the record, nor links to many, and of a grip no words.
    const isDrawn = (one) => {
      const field = screen.fieldsAt(one)[one.name]
      return one.name !== inverse && !['one2many', 'many2many'].includes(field?.type) && valueOf(screen, one, 'widget') !== 'handle'
    }
    return { home: home.value, list: parts.find((one) => one.tag === 'list') || null, columns: parts.filter((one) => one.tag === 'field' && isDrawn(one)) }
  })
}

// What stands beside the name of a column.
function noteOf(screen, home) {
  const optional = valueOf(screen, home, 'optional')
  return isHidden(screen, home) ? t('Hidden') : appSays(screen, home, 'column_invisible') || (stateOf(screen, home, 'invisible') === 'when' ? t('At times') : { show: t('May be switched off'), hide: t('Off at first') }[optional] || '')
}

export default {
  name: 'LineColumns',
  components: { PanelPart, PanelPick, PanelSwitch, RowOrder, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const table = useTable(screen)
    const { head, choose } = useChoosing()
    const isLocked = computed(() => !isOpen(screen, table.value.home, 'inside'))
    // Those that are there whatever anybody switches: one of them has to stay.
    const lasting = computed(() => table.value.columns.filter((home) => !isHidden(screen, home) && !valueOf(screen, home, 'optional')))
    const isLast = (home) => lasting.value.length === 1 && keyOf(lasting.value[0]) === keyOf(home)
    const rows = computed(() => table.value.columns.map((home) => ({ key: keyOf(home), home, name: screen.nameNow(home), icon: pictureFor(screen.fieldsAt(home)[home.name]), isOff: isHidden(screen, home), isNew: Boolean(home.added), isLast: isLast(home), note: noteOf(screen, home) })))
    const rowOf = (key) => rows.value.find((row) => row.key === key)

    const turn = ({ home, isOff, isNew }) => {
      if (isNew) {
        screen.putBack(home)
      } else if (isOff) {
        screen.change(withColumnShown(screen, home))
      } else {
        screen.takeAway(withYes(screen, home, 'invisible'), 'invisible', home)
      }
    }
    const pick = (home) => choose(() => screen.pick(screen.nodeOf(home)))
    const holder = ref(null)
    const { landing, take, press, said } = useLines({
      list: () => holder.value,
      nameOf: (key) => rowOf(key)?.name || '',
      put(key, { after }) {
        const [{ home }, other] = [rowOf(key), rowOf(after) || rows.value.find((row) => row.key !== key)]
        screen.change((changes) => moved(changes, home, after ? 'after' : 'before', other.home))
      },
    })
    const landsAt = computed(() => (landing.value ? rows.value.findIndex((row) => row.key === landing.value.after) + 1 : -1))

    // ---- a new one ----

    const find = ref('')
    const added = ref('') // what the last one is called, for those who hear the page
    watch(() => screen.picked, () => (find.value = ''))
    const offered = computed(() => {
      const { home, columns, list } = table.value
      const fits = (field) => KINDS.includes(field.type) && !field.file && !INNER.includes(field.name) && field.name !== screen.fields[home.name].inverse && !ofOneCompany(field) && !columns.some((one) => one.name === field.name)
      const found = list ? foundFields(find.value, Object.values(screen.fieldsAt(list)).filter(fits)) : []
      return [...found.filter((field) => !isKept(field)), ...found.filter(isKept)]
    })
    const elementOf = (field) => ({ tag: 'field', name: field.name, into: screen.nodeOf(table.value.list) })
    // The table stays picked: whoever puts one in often wants another.
    const add = (field) => {
      const { picked } = screen
      screen.add(elementOf(field))
      screen.picked = picked
      added.value = t('{0} is a column now.', field.label)
    }
    const drag = (event, field) => takeUp(event, screen.dragNew(elementOf(field), field.label))

    // ---- what people can do ----

    const set = (home, attribute, value) => (changes) => withAttribute(changes, home, attribute, value, shippedOf(screen, home, attribute))
    const optional = computed(() => valueOf(screen, screen.picked, 'optional'))
    const mayBeSwitched = computed(() => screen.picked.tag === 'field' && !isLocked.value && !isHidden(screen, screen.picked) && !isLast(screen.picked))
    // Whoever needs the column is asked about at once: people may leave it switched off.
    const setOptional = (value) => {
      const next = set(screen.picked, 'optional', value)
      if (value) {
        screen.takeAway(next, 'when')
      } else {
        screen.change(next)
      }
    }
    const isTyped = computed(() => Boolean(valueOf(screen, table.value.list, 'editable')))
    const can = (deed) => canBeDone(screen, table.value.list, deed)
    const setTyped = (on) => {
      const { list } = table.value
      if (on) {
        screen.takeAway(set(list, 'editable', shippedOf(screen, list, 'editable') || 'bottom'), 'rows', list)
      } else {
        screen.change(set(list, 'editable', ''))
      }
    }
    const setDeed = (deed, on) => screen.change(withDeed(screen, table.value.list, deed, on))
    // A list of lines is picked as its table, whoever picks it.
    watch(
      () => screen.picked,
      (home) => home?.lines && home.tag === 'list' && screen.pick(screen.nodeOf(home)),
      { immediate: true },
    )
    // Where the table draws the list another model has: the menu that leads there.
    const elsewhere = computed(() => firstMenuOf(state.menus, screen.fields[table.value.home.name].model))
    return { screen, table, head, choose, isLocked, rows, turn, pick, OPTIONAL: [['', t('No')], ['show', t('On at first')], ['hide', t('Off at first')]], holder, take, press, said, landsAt, find, added, offered, add, drag, pictureFor, optional, mayBeSwitched, setOptional, isTyped, can, setTyped, setDeed, elsewhere, t }
  },
}
</script>

<template>
  <div v-if="table" ref="head" class="st-of-lines" tabindex="-1">
    <template v-if="screen.picked.lines">
      <button type="button" class="st-button" @click="pick(table.home)"><StudioIcon name="bars" />{{ t('The whole table') }}</button>
      <PanelPick v-if="mayBeSwitched" :label="t('People may switch the column on and off')" :model-value="optional" :choices="OPTIONAL" @update:model-value="setOptional" />
    </template>
    <PanelPart v-else-if="!table.list" :title="t('Columns')">
      <p class="st-hint">{{ t('This table looks like the list of its records does anywhere else. Its columns are arranged there.') }}</p>
      <a v-if="elsewhere" class="st-button" :href="`#/screens/${elsewhere.action}.list`"><StudioIcon name="on" />{{ t('Go to that list') }}</a>
    </PanelPart>
    <template v-else>
      <PanelPart :title="t('Columns')">
        <div ref="holder" class="st-column-rows">
          <template v-for="(row, at) in rows" :key="row.key">
            <div v-if="landsAt === at" class="st-line-landing" />
            <div class="st-column" :class="{off: row.isOff}" :data-line="row.key">
              <button v-if="rows.length > 1 && !isLocked" type="button" class="st-grip" :aria-label="t('Move {0}. The arrow keys move it.', row.name)" @pointerdown="take($event, row.key)" @keydown="press($event, row.key)"><StudioIcon name="grip" :size="14" /></button>
              <button type="button" class="st-column-name" @click="pick(row.home)"><StudioIcon :name="row.icon" :size="15" /><span>{{ row.name }}<small v-if="row.note">{{ row.note }}</small></span></button>
              <button
                v-if="!isLocked" type="button" class="st-column-eye" :disabled="row.isLast" :aria-pressed="row.isNew ? null : !row.isOff"
                :title="row.isLast ? t('One column has to stay') : row.isNew ? t('Take it off') : row.isOff ? t('Show it') : t('Hide it')" :aria-label="row.isNew ? t('Take {0} off', row.name) : t('{0} is shown', row.name)" @click="turn(row)"
              ><StudioIcon :name="row.isNew ? 'x' : 'eye'" /></button>
            </div>
          </template>
          <div v-if="landsAt === rows.length" class="st-line-landing" />
        </div>
        <p class="st-only-read" role="status">{{ said }}</p>
      </PanelPart>
      <PanelPart v-if="!isLocked" :title="t('Add a column')" folded>
        <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a field')" :aria-label="t('Find a field')"></label>
        <p v-if="!offered.length" class="st-hint">{{ find ? t('No field is called that.') : t('Every field is a column already.') }}</p>
        <div class="st-offers"><button v-for="field in offered" :key="field.name" type="button" class="st-choice" :title="field.help || ''" @pointerdown="drag($event, field)" @click="add(field)"><StudioIcon :name="pictureFor(field)" />{{ field.label }}</button></div>
        <p class="st-only-read" role="status">{{ added }}</p>
      </PanelPart>
      <PanelPart v-if="!isLocked" :title="t('What people can do with the lines')">
        <PanelSwitch :model-value="isTyped" :label="t('Type in the rows')" :hint="isTyped ? '' : t('The lines are only there to be read. A click opens one.')" @update:model-value="setTyped" />
        <template v-if="isTyped">
          <PanelSwitch :model-value="can('create')" :label="t('Lines can be added')" @update:model-value="setDeed('create', $event)" />
          <PanelSwitch :model-value="can('delete')" :label="t('Lines can be deleted')" @update:model-value="setDeed('delete', $event)" />
          <p v-if="!can('create') || !can('delete')" class="st-hint">{{ t('That only takes the buttons off this screen. Who may do it at all is set by roles and rights.') }}</p>
        </template>
        <RowOrder :list="table.list" />
      </PanelPart>
    </template>
  </div>
</template>
