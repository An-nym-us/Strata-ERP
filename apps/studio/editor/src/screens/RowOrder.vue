<script>
// Whether people put the rows of a list, or the lines of a table on a form, in order by dragging them: one of its columns is the grip
// then (widget="handle"), and the number in it keeps the order. `list`: the home of the list.
import { computed, ref, watch } from 'vue'

import { api } from '@client/server/api.js'
import { t } from '@client/shared/texts.js'
import { firstOrder } from '@client/views/views.js'
import PanelSwitch from '../kit/PanelSwitch.vue'
import { useSide } from '../kit/own-side.js'
import { isHidden, valueOf, withColumnShown, withYes } from './at-times.js'
import { added, isAlways, putBack, withAttribute } from './changes.js'
import { homesIn } from './homes.js'
import { shippedOf } from './naming.js'

const NUMBER = 'sequence' // the server takes no other (CanBeGrip in Changes.cpp)
const GRIP = 'handle'
const HIDING = ['invisible', 'column_invisible']

// By what the records of a model are sorted where the list says nothing of it: null until that is known, '' where it cannot be.
function useModelOrder(model) {
  const order = ref(null)
  const learn = async (name) => {
    order.value = null
    const told = await api.describe(name).catch(() => null)
    if (model() === name) {
      order.value = told?.order || ''
    }
  }
  watch(model, learn, { immediate: true })
  return order
}

export default {
  name: 'RowOrder',
  components: { PanelSwitch },
  props: { list: Object },

  setup(props, { expose }) {
    expose({})
    const screen = useSide()
    const isLines = computed(() => Boolean(props.list.lines))
    const modelOrder = useModelOrder(() => (isLines.value ? screen.fields[props.list.lines].model : screen.model))
    // The order the rows stand in before anybody sorts them, and whether that is by the number a grip changes.
    const order = computed(() => (!isLines.value && firstOrder(screen.arch)) || firstOrder({ attrs: { default_order: modelOrder.value } }))
    const hasOrder = computed(() => {
      const number = screen.fieldsAt(props.list)[NUMBER]
      return number?.type === 'integer' && number.sortable && !number.readonly && order.value.split(', ')[0] === NUMBER
    })
    // The columns as they are wanted now. One of a list of its own that the app takes off by `column_invisible` stays off whatever is set.
    const columns = computed(() => {
      const isColumn = (one) => one.tag === 'field' && (one.lines || '') === (props.list.lines || '')
      return homesIn(screen.shipped, screen.wanted(), props.list).filter((one) => isColumn(one) && (isLines.value || !isAlways(valueOf(screen, one, 'column_invisible'))))
    })
    const grip = computed(() => columns.value.find((one) => valueOf(screen, one, 'widget') === GRIP) || null)
    const isOn = computed(() => Boolean(grip.value) && !isHidden(screen, grip.value))
    const isOffered = computed(() => Boolean(grip.value) || hasOrder.value)
    const hint = computed(() => {
      if (!isOffered.value) {
        return modelOrder.value === null ? '' : t('These records have no order of their own.')
      }
      if (!isLines.value) {
        return t('It works while the list is not grouped and not sorted by a column.')
      }
      return valueOf(screen, props.list, 'editable') ? t('It works where the lines can be changed.') : t('It works once people type in the rows.')
    })

    // The column of the number is the grip, and is put in before the others where there is none.
    const withGrip = (changes) => {
      const column = grip.value || columns.value.find((one) => one.name === NUMBER)
      if (!column) {
        const [first] = columns.value
        return added(changes, { tag: 'field', name: NUMBER }, first ? 'before' : 'inside', first || props.list, { widget: GRIP })
      }
      const shown = isHidden(screen, column) ? withColumnShown(screen, column)(changes) : changes
      return withAttribute(shown, column, 'widget', GRIP, shippedOf(screen, column, 'widget'))
    }
    // Without a grip its number would be a column like any other: one the app ships as a grip, or hidden, is hidden.
    const withoutGrip = (changes) => {
      const [home, shipped] = [grip.value, shippedOf(screen, grip.value, 'widget')]
      if (home.added) {
        return putBack(changes, home)
      }
      const plain = withAttribute(changes, home, 'widget', shipped, shipped)
      return shipped === GRIP || HIDING.some((one) => isAlways(shippedOf(screen, home, one))) ? withYes(screen, home, 'invisible')(plain) : plain
    }
    const turn = (on) => screen.change(on ? withGrip : withoutGrip)
    return { isOn, isOffered, hint, turn, t }
  },
}
</script>

<template>
  <PanelSwitch :model-value="isOn" :label="t('Put rows in order by dragging')" :hint="hint" :disabled="!isOffered" @update:model-value="turn" />
</template>
