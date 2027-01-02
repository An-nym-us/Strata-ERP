// The fields of linked records a printed document can show, one link away: "partner_id.vat", called "Customer: Tax ID". They are learnt as
// the person who arranges, by the ordinary ways, so that what they may not see is not offered; the server asks the same (Paper.cpp).
import { computed, reactive, ref, watch } from 'vue'

import { fieldsOf } from '@client/shared/exchange.js'
import { isMany } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { finds } from '../kit/finding.js'
import { calledAlong, isPath, isPrinted } from './paper.js'

const MOST_LINKS = 40 // that are looked through for what is typed
const MOST_FOUND = 20
const LEAST_LETTERS = 2

export const isLink = (field) => field.type === 'many2one' && Boolean(field.model)
// The labels a new part needs for what it shows of linked records, by the paths: {} where it shows none.
export const labelsFor = (fields) => Object.fromEntries(fields.filter((field) => isPath(field.name)).map((field) => [field.name, field.called]))
// A part with them.
export const withLabels = (element, fields) => {
  const labels = labelsFor(fields)
  return Object.keys(labels).length ? { ...element, labels } : element
}

// The fields of what a link leads to, each by its path: { ...field, name: the path, called, of: what the link is called }.
async function beyond(link) {
  const all = await fieldsOf(link.model).catch(() => [])
  const fits = (field) => isPrinted(field) && !isMany(field) && field.searchable
  return all.filter(fits).map((field) => {
    const name = `${link.name}.${field.name}`
    return { ...field, name, called: calledAlong(name, { [link.name]: link }, { [name]: field }), of: link.label }
  })
}

// Choosing among them. `links()`: the links there are, `find`: a ref of what is typed, `fits(field)`: whether one is wanted here.
// `into`: the link whose fields are shown, null for none.
export function useLinked(links, find, fits = () => true) {
  const known = reactive({}) // by the path of a link: its fields
  const into = ref(null)
  const isAsked = computed(() => find.value.trim().length >= LEAST_LETTERS)
  const learn = async (link) => {
    if (!known[link.name]) {
      const learnt = await beyond(link)
      Object.assign(known, { [link.name]: learnt })
    }
  }
  const open = async (link) => {
    await learn(link)
    find.value = ''
    into.value = link
  }
  watch(isAsked, (on) => on && Promise.all(links().slice(0, MOST_LINKS).map(learn)))
  const byLabel = (one, other) => one.label.localeCompare(other.label)
  const inside = computed(() => (into.value ? (known[into.value.name] || []).filter((field) => fits(field) && finds(find.value, field.label)).sort(byLabel) : []))
  const found = computed(() => (isAsked.value && !into.value ? links().flatMap((link) => known[link.name] || []).filter((field) => fits(field) && finds(find.value, field.label)).sort(byLabel).slice(0, MOST_FOUND) : []))
  const back = () => {
    into.value = null
    find.value = ''
  }
  const title = computed(() => (into.value ? t('Fields of: {0}', into.value.label) : ''))
  const foundAs = (field) => t('{0}, of {1}', field.label, field.of)
  return reactive({ into, title, inside, found, foundAs, open, back })
}
