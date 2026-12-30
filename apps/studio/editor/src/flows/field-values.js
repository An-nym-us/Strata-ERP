// The fields a step changes, for its panel (FlowEdit.vue): which can still be chosen, by which way each gets its value, and saying it.
import { computed, reactive } from 'vue'

import { begunBy, isUnsaid, settable, wayOf } from './flow-fields.js'

// `board`: the side for automations; `step`: a ref of the step that is picked, one that changes fields where anything here is used.
export function useFieldValues(board, step) {
  const free = computed(() => settable(board.own, board.offer.settable).filter((field) => !step.value.fields.some((one) => one.name === field.name)))
  const setValue = (name, value, key) => board.say({ fields: step.value.fields.map((one) => (one.name === name ? { name, value } : one)) }, key)
  const addField = (name) => board.say({ fields: [...step.value.fields, { name, value: begunBy('is') }] })
  const dropField = (name) => board.say({ fields: step.value.fields.filter((one) => one.name !== name) })

  // The ways that were picked, by the step and the field: one by which nothing is said yet is not in the flow.
  const picked = reactive({})
  const placeOf = (one) => `${board.picked} ${one.name}`
  const wayFor = (one) => wayOf(one.value, picked[placeOf(one)])
  const setWay = (one, way) => {
    picked[placeOf(one)] = way
    if (!isUnsaid(one.value) || !isUnsaid(begunBy(way))) {
      setValue(one.name, begunBy(way))
    }
  }
  const setFixed = (one, value) => (value === null ? setWay(one, 'is') : setValue(one.name, { is: value }))
  // Days from today are told by a number and which way it counts.
  const setDays = (one, days, isBefore) => setValue(one.name, { today: isBefore ? -days : days }, `days of ${one.name}`)
  return { free, setValue, addField, dropField, wayFor, setWay, setFixed, setDays }
}
