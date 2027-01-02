// The paper of a company beside the document that is shown on it (CompanyPaper.h): the draft of it, the company as its documents look with
// that draft, and what changed of it in words.
import { computed, reactive } from 'vue'

import { session } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import { same } from '../kit/written.js'
import { shortened } from './paperchanges.js'

const IN_COMPANY = { look: 'report_look', primary: 'primary_color', secondary: 'secondary_color', font: 'font', format: 'paper_format', width: 'paper_width', height: 'paper_height', tagline: 'report_header', footer: 'report_footer' }
const MOST_LINES = 2 // under the name, and at the foot
const NEEDED = 3 // how many times as bright as a colour white has to be, so that it can be read on it

// A paper as the fields of its company.
export const asCompany = (paper) => Object.fromEntries(Object.entries(paper).map(([member, value]) => [IN_COMPANY[member], value]))

// How bright a part of a colour is to the eye, and whether the whole is hard to read on white (WCAG 2, contrast).
const brightness = (part) => (part <= 0.040_45 ? part / 12.92 : ((part + 0.055) / 1.055) ** 2.4)
export function isHardToRead(color) {
  const [red, green, blue] = [1, 3, 5].map((at) => brightness(Number.parseInt(color.slice(at, at + 2), 16) / 255))
  return 1.05 / ((0.2126 * red) + (0.7152 * green) + (0.0722 * blue) + 0.05) < NEEDED
}

// The same paper with this member said otherwise. Only a size of one's own has two sides, which begin as `sides`.
export function withPaper(paper, member, value, sides) {
  const { width, height, ...rest } = { ...paper, [member]: ['tagline', 'footer'].includes(member) ? value.split('\n').slice(0, MOST_LINES).join('\n') : value }
  return rest.format === 'custom' ? { ...rest, width: width ?? sides[0], height: height ?? sides[1] } : rest
}
const sizeOf = ({ format, width, height }) => [format, width, height]
export const hasOtherSize = (paper, before) => !same(sizeOf(paper), sizeOf(before))

// `called(field, value)`: a choice in words.
const SAID = {
  look: (value, { called }) => t('The look is {0}', called('report_look', value)),
  primary: (value) => t('The main colour is {0}', value),
  secondary: (value) => t('The second colour is {0}', value),
  font: (value, { called }) => t('The letters are {0}', called('font', value)),
  tagline: (value) => (value ? t('Under the name stands: {0}', shortened(value)) : t('Nothing stands under the name')),
  footer: (value) => (value ? t('At the foot of each page stands: {0}', shortened(value)) : t('Nothing stands at the foot')),
}

// `draft`: of studio.paper (draft.js). `screen`: whose sheet shows the company.
export function paperBeside(screen, draft) {
  const fields = reactive({}) // of a company, by their names, once the draft was opened
  const learnFields = async () => Object.assign(fields, Object.fromEntries((await fieldsOf('res.company')).map((field) => [field.name, field])))
  const papers = reactive({
    draft,
    fields,
    chosen: 0, // the company somebody wants to see the document with, 0 for that of its record
    // The company the sheet shows, as it is published, and as it looks with the draft.
    company: computed(() => screen.later.sheet?.company || {}),
    isOpen: computed(() => draft.ready && draft.thing === papers.company.id),
    shown: computed(() => (papers.isOpen ? { ...papers.company, ...asCompany(draft.content) } : papers.company)),
    companies: computed(() => session.user?.companies || []), // those the person works in: { id, name }
    async open() {
      const { id } = papers.company
      if (id && !papers.isOpen) {
        await Promise.all([learnFields(), draft.open(id)])
      }
    },
    async choose(id) {
      await draft.keep()
      papers.chosen = id
      await screen.show(screen.record)
      await papers.open()
    },
    set(member, value) {
      const { paper_width: wide, paper_height: high } = papers.company
      draft.change(withPaper(draft.content, member, value, [wide || 210, high || 297]), member)
    },
    called: (name, value) => papers.fields[name]?.selection?.find((one) => one.value === value)?.label || value,
    sentences() {
      const [now, before] = [draft.content, draft.published.content]
      const sized = now.format === 'custom' ? t('The paper is {0} by {1} millimetres', now.width, now.height) : t('The paper is {0}', papers.called('paper_format', now.format))
      return [...Object.entries(SAID).filter(([member]) => now[member] !== before[member]).map(([member, say]) => say(now[member], papers)), ...(hasOtherSize(now, before) ? [sized] : [])]
    },
  })
  return papers
}
