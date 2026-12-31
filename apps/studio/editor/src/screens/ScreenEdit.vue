<script>
// The panel for the element that is picked on a screen.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import PanelPart from '../kit/PanelPart.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import PickList from '../kit/PickList.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import ButtonWork from './ButtonWork.vue'
import FieldLook from './FieldLook.vue'
import FilterRules from './FilterRules.vue'
import LineColumns from './LineColumns.vue'
import OnlyWhen from './OnlyWhen.vue'
import ScreenSettings from './ScreenSettings.vue'
import { partName, partsOf } from '@client/charts/measures.js'
import { isWork } from './buttons.js'
import { hiddenBy, isAbout, madeAs, remade, rolesAt, withAttribute, withRoles } from './changes.js'
import { useChoosing } from './choosing.js'
import { pictureFor } from './fields.js'
import { isOpen as isOpenAt, mayBeCalled, shippedOf } from './naming.js'
import { isStudios, keyOf } from './places.js'
import { stepsOfPicked } from './pointing.js'

export default {
  name: 'ScreenEdit',
  components: { ButtonWork, FieldLook, FilterRules, LineColumns, OnlyWhen, PanelPart, PanelPick, PanelRoles, PanelSwitch, PanelText, PickList, ScreenSettings, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const { head, choose } = useChoosing()
    const node = computed(() => screen.pickedNode())
    const field = computed(() => screen.fieldOf(node.value))
    const shipped = (attribute) => shippedOf(screen, screen.picked, attribute)
    const set = (attribute, value) => {
      const [picked, was] = [screen.picked, shipped(attribute)]
      screen.change((changes) => withAttribute(changes, picked, attribute, value, was), `${attribute} ${keyOf(picked)}`)
    }
    // What stood before the words were typed: who needs a thing by its name is asked about when they are done, not with every
    // letter.
    let typed = null
    const named = () => {
      if (typed) {
        const { before, home } = typed
        typed = null
        screen.renamed(before, home)
      }
    }
    const typeName = (value) => {
      typed ||= { before: screen.wanted(), home: screen.picked }
      set('string', value)
    }
    watch(() => screen.picked, named)
    onBeforeUnmount(named)

    const isOpen = (thing) => isOpenAt(screen, screen.picked, thing)
    const words = computed(() => ({ named: mayBeCalled(screen, node.value), placeholder: isOpen('placeholder') && screen.kind === 'form' && Boolean(field.value) && ['char', 'text', 'integer', 'float', 'many2one'].includes(field.value.type) }))

    const asksRoles = computed(() => isOpen('roles') && !screen.picked.lines && !['form', 'sheet', 'list', 'card', 'search'].includes(node.value.tag))

    // Whoever picks the whole form is offered what can be done on it, unless an app decides that later: this panel says so already.
    const hasSettings = computed(() => screen.kind === 'form' && node.value === screen.arch && isOpen('look'))

    // The total under a column of numbers: its attribute is what the total is called. The server adds up a list of its own, and only
    // numbers that are stored, by which it can sort as well; the lines within a form are added up in the browser, whatever they hold.
    // A column has a total or an average. What stands there otherwise, from the app or from before, can still be taken away.
    const isAdded = () => ['integer', 'float', 'monetary'].includes(field.value?.type) && !node.value.attrs.avg && (screen.picked.lines ? true : screen.kind === 'list' && field.value.sortable)
    const canSum = computed(() => isOpen('sum') && Boolean(node.value.attrs.sum || shipped('sum') || isAdded()))
    const sum = (on) => set('sum', on ? shipped('sum') || t('Total') : '')

    const roles = computed(() => rolesAt(screen.homes, screen.picked))
    const setRoles = (keys) => {
      const { picked } = screen
      const next = (changes) => withRoles(changes, picked, keys)
      if (keys.length) {
        screen.takeAway(next, 'roles') // also with one role less: that is for fewer people
      } else {
        screen.change(next)
      }
    }
    // Somebody who may not hide a thing chose to keep it to a role instead.
    const finder = ref(null)
    const goToRoles = () =>
      nextTick().then(() => {
        if (screen.asksRole && finder.value) {
          screen.asksRole = false
          finder.value.focus()
        }
      })
    onMounted(goToRoles)
    watch(() => screen.asksRole, goToRoles)

    // One of those nobody sees was chosen: a part of a search is there again at once, of any other the panel says why it is hidden.
    const showAgain = (home) => {
      if (screen.kind === 'search') {
        screen.putBack(home)
      } else {
        choose(() => Object.assign(screen, { picked: home }))
      }
    }

    // What the screen says of who sees it, whatever is chosen here.
    const seen = computed(() => screen.whoSees(node.value))

    // One place on or back among those beside it.
    const steps = computed(() => stepsOfPicked(screen))
    // A grouping of Studio's own by a date: by which part of the calendar.
    const calendar = computed(() => {
      const [name, part] = String(madeAs(screen.homes, screen.picked)?.group_by || '').split(':')
      return part ? { name, part, choices: partsOf(screen.fields[name]).map((one) => [one, partName(one)]) } : null
    })
    const setPart = (part) => {
      const [picked, { name }] = [screen.picked, calendar.value]
      screen.change((changes) => remade(changes, picked, { group_by: `${name}:${part}` }))
    }
    // The rules of a filter of Studio's own. One that is called what its rules said is called what they say now.
    const rules = computed(() => madeAs(screen.homes, screen.picked)?.conditions || null)
    const setRules = ({ conditions, before, words: said }) => {
      const [picked, isCalledSo] = [screen.picked, node.value.attrs.string === before]
      screen.change((changes) => {
        const next = remade(changes, picked, { conditions })
        return isCalledSo ? withAttribute(next, picked, 'string', said) : next
      })
    }
    // A button of Studio's own: what it does, how it looks and what it asks. An app's does what the app says.
    const isChoosing = ref(false)
    watch(() => screen.picked, () => (isChoosing.value = false))
    const work = computed(() => (node.value.tag === 'button' && madeAs(screen.homes, screen.picked)) || null)
    const setWork = ({ work: wanted }) => {
      isChoosing.value = false
      screen.setWork(wanted)
    }
    const say = (more, key = '') => {
      const { picked } = screen
      screen.change((changes) => remade(changes, picked, more), key && `${key} ${keyOf(picked)}`)
    }
    // One at the most is the main one: of two that stand out neither does.
    const setMain = (on) => {
      const { picked } = screen
      screen.change((changes) => remade(changes.filter(isWork).reduce((list, one) => (on && one.new.main ? remade(list, one.what, { main: undefined }) : list), changes), picked, { main: on || undefined }))
    }
    const setAsk = (on) => say({ ask: on ? t('Are you sure?') : undefined })
    // What is hidden cannot be clicked any more: it is picked from a list.
    const hidden = computed(() => hiddenBy(screen.homes))
    const touched = computed(() => screen.homes.some((change) => isAbout(change, screen.picked)))
    return { screen, head, choose, pictureFor, showAgain, seen, rules, setRules, node, field, work, isChoosing, setWork, say, setMain, setAsk, calendar, setPart, hasSettings, canSum, sum, words, asksRoles, set, typeName, named, isOpen, finder, roles, setRoles, steps, touched, hidden, isStudios, keyOf, t }
  },
}
</script>

<template>
  <template v-if="!node">
    <div class="st-empty" :class="{short: hidden.length}"><StudioIcon name="form" :size="34" /><b>{{ t('Nothing picked yet') }}</b>
      <p>{{ t('Click something to change it, or drag it to another place.') }}</p></div>
    <PickList :things="screen.standing()" @pick="choose(() => screen.pick($event.node))" />
    <PanelPart v-if="hidden.length" :title="screen.kind === 'search' ? t('Taken off') : t('Hidden')"><p class="st-hint">{{ t('Nobody sees these. Choose one to show it again.') }}</p>
      <button v-for="home in hidden" :key="keyOf(home)" type="button" class="st-choice" @click="showAgain(home)">{{ screen.nodeOf(home) ? screen.nameNow(home) : screen.nameAt(home) }}</button></PanelPart>
  </template>
  <template v-else>
    <header ref="head" class="st-head" tabindex="-1"><StudioIcon :name="field ? pictureFor(field) : screen.pictures[node.tag] || 'form'" :size="20" /><b>{{ screen.nameNow(screen.picked) }}</b><span class="st-kind">{{ screen.names[screen.picked.tag] }}</span></header>
    <p v-if="touched" class="st-hint"><i class="st-mark" />{{ t('Changed in Studio') }}</p>
    <p v-for="line in screen.decidedLines(screen.picked)" :key="line.app" class="st-later"><StudioIcon name="lock" :size="15" /><span>{{ t('{0} decides this after Studio: {1}. A change of it here would not be seen.', line.app, line.words) }}</span></p>
    <LineColumns />
    <PanelText v-if="words.named" :label="t('Label')" :model-value="node.attrs.string || ''" :placeholder="field ? field.label : ''" :most="work ? 60 : 0" @update:model-value="typeName" @typed="named" />
    <PanelText v-if="words.placeholder" :label="t('Grey text while it is empty')" :model-value="node.attrs.placeholder || ''" @update:model-value="set('placeholder', $event)" />
    <PanelPart v-if="work" :title="t('What it does')">
      <p class="st-deed">{{ screen.deed(work) }}</p>
      <button type="button" class="st-button" @click="isChoosing = true"><StudioIcon name="link" />{{ t('Choose something else...') }}</button>
      <PanelSwitch v-if="work.does === 'open'" :model-value="Boolean(work.main)" :label="t('The main button')" :hint="t('It stands out from the others.')" @update:model-value="setMain" />
      <PanelSwitch :model-value="work.ask !== undefined" :label="t('Ask first')" @update:model-value="setAsk" />
      <PanelText v-if="work.ask !== undefined" :label="t('The question')" :model-value="work.ask" :most="300" @update:model-value="say({ask: $event}, 'ask')" />
    </PanelPart>
    <p v-else-if="node.tag === 'button'" class="st-hint">{{ isStudios(node) ? t('This button comes from another screen. What it does is chosen there.') : t('What it does is up to the app.') }}</p>
    <ButtonWork v-if="isChoosing && work" :work="work" @close="isChoosing = false" @done="setWork" />
    <FilterRules v-if="rules" :key="keyOf(screen.picked)" :model="screen.model" :conditions="rules" @remake="setRules" />
    <PanelPick v-if="calendar" :label="t('By')" :model-value="calendar.part" :choices="calendar.choices" listed @update:model-value="setPart" />
    <OnlyWhen />
    <PanelSwitch v-if="canSum" :model-value="Boolean(node.attrs.sum)" :label="t('Total under the column')" @update:model-value="sum" />
    <FieldLook />
    <ScreenSettings v-if="hasSettings" />
    <PanelPart v-if="asksRoles" :title="t('Who sees it')">
      <p v-if="screen.areGone(roles)" class="st-warning">{{ t('The roles this was kept to are not there any more, so nobody sees it. Choose others, or take them off.') }}</p>
      <p v-for="line in seen" :key="line" class="st-later"><StudioIcon name="lock" :size="15" /><span>{{ line }}</span></p>
      <PanelRoles ref="finder" :model-value="roles" :roles="screen.roles" :hint="t('Everybody the app shows it to. If you add roles, only those of them who have one of the roles still see it.')" @update:model-value="setRoles" />
    </PanelPart>
    <footer class="st-acts">
      <button v-for="step in steps" :key="step.key" type="button" class="st-button" :disabled="step.off" @click="step.run()"><StudioIcon :name="step.icon" />{{ step.label }}</button>
      <button v-if="screen.kind === 'search' && node.tag !== 'search'" type="button" class="st-button" @click="screen.takeOff()"><StudioIcon name="trash" />{{ t('Take it off') }}</button>
      <button v-if="touched && !(screen.kind === 'search' && screen.picked.added)" type="button" class="st-button" @click="screen.putBack()"><StudioIcon :name="screen.picked.added ? 'trash' : 'undo'" />{{ screen.picked.added ? t('Take it off') : t('Put it back') }}</button>
    </footer>
  </template>
</template>
