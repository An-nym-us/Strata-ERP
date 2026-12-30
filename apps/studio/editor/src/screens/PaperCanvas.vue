<script>
// A printed document on paper, with one record in it: the sheet in the size, the look, the colours and the letters of the company, and
// the glass over it (pointing.js). It shows how things stand to each other; how the lines and pages break, the printed file alone knows.
import { computed, ref } from 'vue'

import { nameOf, pictureOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import LaterLine from './LaterLine.vue'
import OtherRecord from './OtherRecord.vue'
import PaperPart from './PaperPart.vue'
import PointingGlass from './PointingGlass.vue'
import ScreenKinds from './ScreenKinds.vue'
import { partsOf } from './paper.js'
import { usePointing } from './pointing.js'

const COLOR = /^#[0-9a-f]{6}$/iu
const LOOKS = ['light', 'boxed', 'bold', 'striped']
const SIZES = { a4: [210, 297], letter: [215.9, 279.4], legal: [215.9, 355.6], a5: [148, 210] } // millimetres
const LETTERS = 9.5 / 2.835 // millimetres: how high the usual letters are on paper

export default {
  name: 'PaperCanvas',
  components: { LaterLine, OtherRecord, PaperPart, PointingGlass, ScreenKinds, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const paper = ref(null)
    const isChoosing = ref(false)
    const drawn = computed(() => partsOf(screen.later.seen, screen.later.sheet, screen.fields))
    const company = computed(() => screen.later.sheet.company)
    const look = computed(() => (LOOKS.includes(company.value.report_look) ? company.value.report_look : LOOKS[0]))
    // The usual size of a country is for the server to know: such a sheet is drawn as A4, and not told where it ends.
    const isKnown = computed(() => company.value.paper_format in SIZES || company.value.paper_format === 'custom')
    const style = computed(() => {
      const { paper_format: format, paper_width: wide, paper_height: high, primary_color: primary, secondary_color: secondary } = company.value
      const [width, height] = format === 'custom' && wide > 0 && high > 0 ? [wide, high] : SIZES[format] || SIZES.a4
      return { '--letters': `${(LETTERS / width) * 100}cqw`, '--high': `${(height / width) * 100}cqw`, '--wide': `${width}mm`, '--primary': COLOR.test(primary || '') ? primary : '#1f4e79', '--secondary': COLOR.test(secondary || '') ? secondary : '#6b788c' }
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
    const recordName = computed(() => (screen.record.id ? nameOf(screen.model, screen.record.id) : ''))
    return { screen, paper, isChoosing, drawn, company, look, isKnown, style, address, logo, shows, isUntitled, pointing, recordName, t }
  },
}
</script>

<template>
  <ScreenKinds />
  <LaterLine v-if="screen.later.views.length && !screen.looking" />
  <p v-if="!screen.record.id" class="st-warning">{{ t('There is no "{0}" yet. Make one, and you see it on paper here.', screen.views.description) }}</p>
  <p v-else class="st-shown"><StudioIcon name="eye" /><span>{{ t('Shown with {0}', recordName) }}</span><button type="button" class="st-button" @click="isChoosing = true">{{ t('Another record') }}</button></p>
  <OtherRecord v-if="isChoosing" @close="isChoosing = false" />
  <div ref="paper" class="st-paper st-screen" :class="[`look-${look}`, {looking: screen.looking, serif: company.font === 'serif'}]" :style="style">
    <article class="st-sheet" data-part="0" @load.capture="pointing.measure">
      <header class="st-sheet-head">
        <div><img v-if="logo" :src="`/api/files/${logo}/small`" alt=""><b v-else>{{ company.name }}</b><small v-if="company.report_header">{{ company.report_header }}</small></div>
        <address><span v-for="(line, at) in address" :key="at">{{ line }}</span></address>
      </header>
      <address v-if="screen.later.sheet.addressee.length" class="st-sheet-to"><span v-for="(line, at) in screen.later.sheet.addressee" :key="at">{{ line }}</span></address>
      <template v-for="title in drawn.titles" :key="title.at">
        <h1 v-if="shows(title)" :data-part="title.at" :class="{pale: title.why || title.empty}">{{ title.word }}<span v-for="fact in title.facts.filter((one) => !one.empty || !screen.looking)" :key="fact.at" :data-part="fact.at" :class="{pale: fact.empty}">{{ ` ${fact.text || fact.label}` }}</span><small v-if="title.why" class="st-why">{{ title.why }}</small></h1>
      </template>
      <h1 v-if="isUntitled">{{ drawn.name }}</h1>
      <template v-for="part in drawn.parts" :key="part.at"><PaperPart v-if="shows(part)" :part="part" :looking="screen.looking" :nothing="screen.record.id ? t('Nothing to show here') : ''" /></template>
      <footer v-if="company.report_footer" class="st-sheet-foot">{{ company.report_footer }}</footer>
      <i v-if="isKnown" class="st-sheet-end"><span>{{ t('About here the page ends') }}</span></i>
    </article>
    <PointingGlass :pointing="pointing" />
  </div>
</template>
