<script>
// A printed document on paper, with one record in it: the sheet in the size, the look, the colours and the letters of the company, and
// the glass over it (pointing.js). It shows how things stand to each other; how the lines and pages break, the printed file alone knows.
import { computed, nextTick, ref, watch } from 'vue'

import { nameOf, pictureOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import CodePicture from './CodePicture.vue'
import LabelPaper from './LabelPaper.vue'
import LabelTools from './LabelTools.vue'
import LaterLine from './LaterLine.vue'
import OtherRecord from './OtherRecord.vue'
import PaperPart from './PaperPart.vue'
import PointingGlass from './PointingGlass.vue'
import ScreenKinds from './ScreenKinds.vue'
import { partsOf } from './paper.js'
import { usePointing } from './pointing.js'
import { labelSheet, pairIn, usualPaper } from './sheet.js'

const COLOR = /^#[0-9a-f]{6}$/iu
const LOOKS = ['light', 'boxed', 'bold', 'striped']
const LETTERS = 9.5 / 2.835 // millimetres: how high the usual letters are on paper

export default {
  name: 'PaperCanvas',
  components: { CodePicture, LabelPaper, LabelTools, LaterLine, OtherRecord, PaperPart, PointingGlass, ScreenKinds, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const paper = ref(null)
    const isChoosing = ref(false)
    const drawn = computed(() => partsOf(screen.later.seen, screen.later.sheet, screen.fields))
    const company = computed(() => screen.papers.shown)
    const look = computed(() => (LOOKS.includes(company.value.report_look) ? company.value.report_look : LOOKS[0]))
    // The usual size of a country is for the server to know: such a sheet is drawn as A4, and not told where it ends.
    const isKnown = computed(() => Boolean(screen.later.seen.attrs.paper) || usualPaper(company.value).isKnown)
    const sheet = computed(() => screen.later.seen.attrs)
    const isBare = computed(() => sheet.value.bare === '1')
    // How a sheet of labels is divided; null for a letter.
    const labels = computed(() => labelSheet(sheet.value, usualPaper(company.value).sides))
    const times = ref(2) // how large a label is shown
    // The two sides of the paper: what the document says, else the company.
    const sides = computed(() => {
      const said = pairIn(sheet.value.paper) || usualPaper(company.value).sides
      const { orientation } = sheet.value
      return orientation ? [...said].sort((one, other) => (orientation === 'landscape' ? other - one : one - other)) : said
    })
    const style = computed(() => {
      const { primary_color: primary, secondary_color: secondary } = company.value
      const [width, height] = sides.value
      const inWidth = (millimetres) => `${(millimetres / width) * 100}cqw`
      const [beside, above] = pairIn(sheet.value.margins) || []
      const margins = beside === undefined ? {} : { '--beside': inWidth(beside), '--above': inWidth(above), '--below': inWidth(above) }
      return { '--letters': inWidth(LETTERS), '--high': inWidth(height), '--wide': `${width}mm`, '--primary': COLOR.test(primary || '') ? primary : '#1f4e79', '--secondary': COLOR.test(secondary || '') ? secondary : '#6b788c', ...margins }
    })
    const address = computed(() => {
      const of = company.value
      return [of.street, of.street2, [of.zip, of.city].filter(Boolean).join(' '), of.country_id?.name, of.phone, of.email, of.vat].filter(Boolean)
    })
    const logo = computed(() => (company.value.logo && company.value.id ? pictureOf('res.company', company.value.id) : 0))
    const shows = (part) => !screen.looking || (!part.empty && !part.why)
    const isUntitled = computed(() => drawn.value.titles.every((title) => title.empty || title.why))

    // A column is as high as its table.
    function drawings(add) {
      for (const element of paper.value.querySelectorAll('[data-part]')) {
        const [box, whole] = [element, element.matches('th') ? element.closest('table') : element].map((one) => one.getBoundingClientRect())
        add(drawn.value.nodes[element.dataset.part], { left: box.left, right: box.right, top: whole.top, bottom: whole.bottom })
      }
    }
    const pointing = usePointing(screen, { paper, drawings })
    // What is typed for the paper of the company moves what stands under its head.
    watch(company, async () => {
      await nextTick()
      pointing.measure()
    })
    // The head and the foot are the company's: a click there leads to its paper.
    const toCompany = ({ clientX, clientY }) => {
      const isIn = ({ left, right, top, bottom }) => clientX >= left && clientX <= right && clientY >= top && clientY <= bottom
      if (!screen.looking && [...paper.value.querySelectorAll('.st-sheet-head, .st-sheet-foot')].some((one) => isIn(one.getBoundingClientRect()))) {
        screen.tab = 'paper'
      }
    }
    const recordName = computed(() => (screen.record.id ? nameOf(screen.model, screen.record.id) : ''))
    // Why no record is on the paper.
    const noRecord = computed(() => (screen.documents.isOfWindow ? t('Nobody has opened the window yet that prints this. Open it once in the app and choose what is printed: then you see it on paper here. Until then each field stands by its name.') : t('There is no "{0}" yet. Make one, and you see it on paper here.', screen.views.description)))
    return { screen, paper, isChoosing, drawn, company, look, isKnown, isBare, labels, times, sides, style, address, logo, shows, isUntitled, pointing, toCompany, recordName, noRecord, t }
  },
}
</script>

<template>
  <ScreenKinds />
  <LaterLine v-if="screen.later.views.length && !screen.looking" />
  <p v-if="!screen.record.id" class="st-warning">{{ noRecord }}</p>
  <p v-else class="st-shown"><StudioIcon name="eye" /><span>{{ t('Shown with {0}', recordName) }}</span><button type="button" class="st-button" @click="isChoosing = true">{{ t('Another record') }}</button></p>
  <p v-if="screen.papers.chosen" class="st-shown"><StudioIcon name="eye" /><span>{{ t('Shown with the paper of {0}.', company.name) }}</span></p>
  <OtherRecord v-if="isChoosing" @close="isChoosing = false" />
  <div v-if="labels" class="st-with-labels">
    <div ref="paper" class="st-paper st-screen">
      <LabelPaper :drawn="drawn" :sheet="labels" :times="times" :filled="Boolean(screen.record.id)" :looking="screen.looking" :serif="company.font === 'serif'" />
      <PointingGlass :pointing="pointing" />
    </div>
    <LabelTools :times="times" :sheet="labels" :known="isKnown" @zoom="times = $event" />
  </div>
  <div v-else ref="paper" class="st-paper st-screen" :class="[`look-${look}`, {looking: screen.looking, serif: company.font === 'serif'}]" :style="style" @click="toCompany">
    <article class="st-sheet" data-part="0" @load.capture="pointing.measure">
      <header v-if="!isBare" class="st-sheet-head">
        <div><img v-if="logo" :src="`/api/files/${logo}/small`" alt=""><b v-else>{{ company.name }}</b><small v-if="company.report_header">{{ company.report_header }}</small></div>
        <address><span v-for="(line, at) in address" :key="at">{{ line }}</span></address>
      </header>
      <address v-if="screen.later.sheet.addressee.length" class="st-sheet-to"><span v-for="(line, at) in screen.later.sheet.addressee" :key="at">{{ line }}</span></address>
      <template v-for="title in drawn.titles" :key="title.at">
        <h1 v-if="shows(title)" :data-part="title.at" :class="{pale: title.why || title.empty}">{{ title.word }}<span v-for="fact in title.facts.filter((one) => !one.empty || !screen.looking)" :key="fact.at" :data-part="fact.at" :class="{pale: fact.empty}"><CodePicture v-if="fact.code" :kind="fact.code" :text="fact.text" /><template v-else>{{ ` ${fact.text || fact.label}` }}</template><small v-if="fact.noCode && !screen.looking" class="st-why">{{ fact.noCode }}</small></span><small v-if="title.why" class="st-why">{{ title.why }}</small></h1>
      </template>
      <h1 v-if="isUntitled">{{ drawn.name }}</h1>
      <template v-for="part in drawn.parts" :key="part.at"><PaperPart v-if="shows(part)" :part="part" :looking="screen.looking" :paper="sides[0]" :nothing="screen.record.id ? t('Nothing to show here') : ''" /></template>
      <footer v-if="company.report_footer && !isBare" class="st-sheet-foot">{{ company.report_footer }}</footer>
      <i v-if="isKnown" class="st-sheet-end"><span>{{ t('About here the page ends') }}</span></i>
    </article>
    <PointingGlass :pointing="pointing" />
  </div>
</template>
