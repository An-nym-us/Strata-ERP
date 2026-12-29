<script>
// The panel for the element that is picked on a screen.
import { computed, ref } from 'vue'

import PanelPart from '../kit/PanelPart.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import { partName, partsOf } from '@client/charts/measures.js'
import { hiddenBy, isAbout, moved, remade, rolesAt, withAttribute, withRoles } from './changes.js'
import { keyOf, movable, nodeAt, parentsOf, placeOf } from './places.js'

const ICON = { field: 'text', group: 'group', page: 'tab', button: 'button', separator: 'words', filter: 'eye', card: 'form' }
// Which switches each kind of element has; the columns of a list have the first alone.
const SWITCHES = { field: ['invisible', 'required', 'readonly'], group: ['invisible'], page: ['invisible'], button: ['invisible'], separator: ['invisible'], notebook: ['invisible'] }

export default {
  name: 'ScreenEdit',
  components: { PanelPart, PanelPick, PanelSwitch, PanelText, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const node = computed(() => screen.pickedNode())
    const field = computed(() => (node.value && node.value.tag === 'field' ? screen.fields[node.value.attrs.name] || null : null))
    const shippedOf = (attribute) => (!screen.picked.added && nodeAt(screen.shipped, screen.picked)?.attrs[attribute]) || ''
    const set = (attribute, value) => {
      const [picked, shipped] = [screen.picked, shippedOf(attribute)]
      screen.change((changes) => withAttribute(changes, picked, attribute, value, shipped), `${attribute} ${keyOf(picked)}`)
    }
    const words = computed(() => ({ named: ['field', 'group', 'page', 'button', 'separator', 'filter'].includes(node.value.tag) && screen.kind !== 'kanban', placeholder: screen.kind === 'form' && Boolean(field.value) && ['char', 'text', 'integer', 'float', 'many2one'].includes(field.value.type) }))

    // On or off, or an app's own condition, which stays until the switch is used.
    const switches = computed(() =>
      (screen.kind === 'search' ? [] : ['list', 'kanban'].includes(screen.kind) && field.value ? ['invisible'] : SWITCHES[node.value.tag] || [])
        .filter((name) => !(field.value && field.value.readonly && name !== 'invisible'))
        .map((name) => {
          const value = node.value.attrs[name] || ''
          return { name, on: value === '1' || value === 'True', depends: Boolean(value) && !['0', '1', 'True', 'False'].includes(value) }
        }),
    )
    const flip = (name, on) => set(name, on ? '1' : ['', '0', 'False'].includes(shippedOf(name)) ? shippedOf(name) : '0')

    // The total under a column of a list: its attribute is what the total is called.
    const canSum = computed(() => screen.kind === 'list' && Boolean(field.value) && ['integer', 'float', 'monetary'].includes(field.value.type))
    const sum = (on) => set('sum', on ? shippedOf('sum') || t('Total') : '')

    const find = ref('')
    const roles = computed(() => rolesAt(screen.homes, screen.picked))
    const offered = computed(() => {
      const asked = find.value.trim().toLowerCase()
      return asked ? screen.roles.filter((role) => !roles.value.includes(role.key) && role.name.toLowerCase().includes(asked)).slice(0, 8) : []
    })
    const setRoles = (keys) => {
      find.value = ''
      const {picked} = screen
      screen.change((changes) => withRoles(changes, picked, keys))
    }

    // One place up or down among those beside it.
    const beside = computed(() => {
      const parents = parentsOf(screen.arch)
      const row = node.value && movable(parents, node.value) ? parents.get(node.value).children.filter((child) => child.tag) : []
      const at = row.indexOf(node.value)
      return { before: at > 0 ? row[at - 1] : null, after: at >= 0 ? row[at + 1] || null : null }
    })
    const step = (where) => {
      const [picked, other] = [screen.picked, screen.homeOf(beside.value[where])]
      screen.change((changes) => moved(changes, picked, where, other))
    }
    // A grouping of Studio's own by a date: by which part of the calendar.
    const calendar = computed(() => {
      const made = node.value.tag === 'filter' && screen.homes.find((change) => change.do === 'add' && isAbout(change, screen.picked))
      const [name, part] = String((made && made.new.group_by) || '').split(':')
      return part ? { name, part, choices: partsOf(screen.fields[name]).map((one) => [one, partName(one)]) } : null
    })
    const setPart = (part) => {
      const [picked, { name }] = [screen.picked, calendar.value]
      screen.change((changes) => remade(changes, picked, { group_by: `${name}:${part}` }))
    }
    // What is hidden cannot be clicked any more: it is picked from a list.
    const hidden = computed(() => hiddenBy(screen.homes))
    const touched = computed(() => screen.homes.some((change) => isAbout(change, screen.picked)))
    return { screen, node, field, calendar, setPart, canSum, sum, ICON, words, set, switches, flip, find, roles, offered, setRoles, beside, step, placeOf, touched, hidden, keyOf, t }
  },
}
</script>

<template>
  <template v-if="!node">
    <div class="st-empty" :class="{short: hidden.length}"><StudioIcon name="form" :size="34" /><b>{{ t('Nothing picked yet') }}</b>
      <p>{{ t('Click something to change it, or drag it to another place.') }}</p></div>
    <PanelPart v-if="hidden.length" :title="screen.kind === 'search' ? t('Taken off') : t('Hidden')"><p class="st-hint">{{ t('Nobody sees these. Choose one to show it again.') }}</p>
      <button v-for="home in hidden" :key="keyOf(home)" type="button" class="st-choice" @click="screen.kind === 'search' ? screen.putBack(home) : screen.picked = home">{{ screen.nodeOf(home) ? screen.nameNow(home) : screen.nameAt(home) }}</button></PanelPart>
  </template>
  <template v-else>
    <header class="st-head"><StudioIcon :name="ICON[node.tag] || 'form'" :size="20" /><b>{{ screen.nameNow(screen.picked) }}</b><span class="st-kind">{{ screen.names[node.tag] }}</span></header>
    <p v-if="touched" class="st-hint"><i class="st-mark" />{{ t('Changed in Studio') }}</p>
    <PanelText v-if="words.named" :label="t('Label')" :model-value="node.attrs.string || ''" :placeholder="field ? field.label : ''" @update:model-value="set('string', $event)" />
    <PanelText v-if="words.placeholder" :label="t('Grey text while it is empty')" :model-value="node.attrs.placeholder || ''" @update:model-value="set('placeholder', $event)" />
    <PanelPick v-if="calendar" :label="t('By')" :model-value="calendar.part" :choices="calendar.choices" listed @update:model-value="setPart" />
    <PanelPart v-if="switches.length" :title="t('How it behaves')">
      <PanelSwitch
        v-for="one in switches" :key="one.name" :model-value="one.on" :label="{invisible: t('Hidden'), required: t('Has to be filled in'), readonly: t('Only to read')}[one.name]"
        :hint="one.depends ? t('The app decides this for each record.') : ''" @update:model-value="flip(one.name, $event)"
      />
      <PanelSwitch v-if="canSum" :model-value="Boolean(node.attrs.sum)" :label="t('Total under the column')" @update:model-value="sum" />
    </PanelPart>
    <PanelPart v-if="!['form', 'sheet', 'list', 'card', 'search'].includes(node.tag)" :title="t('Who sees it')">
      <p v-if="!roles.length" class="st-hint">{{ t('Everybody the app shows it to. If you add roles, only those of them who have one of the roles still see it.') }}</p>
      <p v-if="screen.areGone(roles)" class="st-warning">{{ t('The roles this was kept to are not there any more, so nobody sees it. Choose others, or take them off.') }}</p>
      <div class="st-chips"><button v-for="key in roles" :key="key" type="button" :title="t('Take this role away')" @click="setRoles(roles.filter((one) => one !== key))">{{ screen.roleName(key) }}<StudioIcon name="x" :size="12" /></button></div>
      <label class="st-find"><StudioIcon name="search" /><input v-model="find" type="text" :placeholder="t('Find a role')"></label>
      <button v-for="role in offered" :key="role.key" type="button" class="st-choice" @click="setRoles([...roles, role.key])"><StudioIcon name="plus" />{{ role.name }}</button>
    </PanelPart>
    <footer class="st-acts">
      <button type="button" class="st-button" :disabled="!beside.before || !placeOf(screen.arch, beside.before)" @click="step('before')"><StudioIcon :name="screen.kind === 'list' ? 'back' : 'up'" />{{ screen.kind === 'list' ? t('To the left') : t('Up') }}</button>
      <button type="button" class="st-button" :disabled="!beside.after || !placeOf(screen.arch, beside.after)" @click="step('after')"><StudioIcon :name="screen.kind === 'list' ? 'on' : 'down'" />{{ screen.kind === 'list' ? t('To the right') : t('Down') }}</button>
      <button v-if="screen.kind === 'search' && node.tag !== 'search'" type="button" class="st-button" @click="screen.takeOff()"><StudioIcon name="trash" />{{ t('Take it off') }}</button>
      <button v-if="touched && !(screen.kind === 'search' && screen.picked.added)" type="button" class="st-button" @click="screen.putBack()"><StudioIcon :name="screen.picked.added ? 'trash' : 'undo'" />{{ screen.picked.added ? t('Take it off') : t('Put it back') }}</button>
    </footer>
  </template>
</template>
