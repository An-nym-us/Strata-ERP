<script>
// One label of a sheet in its true size, or so many times as large, with what has room on it as it is printed; under it what has none, so
// that it can still be picked (layOut in labels.js).
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import CodePicture from './CodePicture.vue'
import { layOut, measurer } from './labels.js'
import { LABEL } from './sheet.js'

export default {
  name: 'LabelPaper',
  components: { CodePicture },

  props: {
    drawn: Object, // the parts of the document (partsOf)
    sheet: Object, // how it is divided (labelSheet)
    times: Number, // how large it is shown
    filled: Boolean, // whether there is a record in it
    looking: Boolean, // as it is printed, with nothing under it
    serif: Boolean,
  },

  setup(props, { expose }) {
    expose({})
    const label = computed(() => layOut(props.drawn, props.sheet, { isFilled: props.filled, measure: measurer(props.serif) }))
    const inPoints = (points) => `${points * props.times}pt`
    const size = computed(() => ({ width: `${props.sheet.wide * props.times}mm`, height: `${props.sheet.high * props.times}mm`, paddingTop: inPoints(LABEL.above) }))
    const styleOf = (row) => ({ fontSize: inPoints(row.size), fontWeight: row.bold ? 700 : 400 })
    const titleStyle = (row) => ({ ...styleOf(row), maxHeight: inPoints(row.size * LABEL.step * row.lines) })
    return { label, inPoints, size, styleOf, titleStyle, t }
  },
}
</script>

<template>
  <article class="st-labels" data-part="0">
    <div class="st-label-paper" :class="{serif}" :style="size">
      <template v-for="(row, nth) in label.rows" :key="nth">
        <h1 v-if="row.kind === 'title'" :data-part="row.at" :style="titleStyle(row)"><span v-for="(piece, place) in row.pieces" :key="place" :data-part="piece.at" :class="{pale: piece.pale}">{{ place ? ` ${piece.text}` : piece.text }}</span></h1>
        <div v-else-if="row.kind === 'group'" :data-part="row.at"><p v-for="fact in row.facts" :key="fact.at" :data-part="fact.at" :class="{pale: fact.pale}" :style="styleOf(fact)">{{ fact.lines[0] }}</p></div>
        <div v-else-if="row.kind === 'words'" :data-part="row.at" :class="{pale: row.pale}" :style="styleOf(row)"><p v-for="(line, place) in row.lines" :key="place">{{ line }}</p></div>
        <div v-else-if="row.kind === 'line'" :data-part="row.at" class="st-label-line" :style="{height: inPoints(row.tall), marginBottom: inPoints(row.tall)}" />
        <div v-else :data-part="row.at" class="st-label-code" :class="row.kind" :style="row.kind === 'code' ? {...styleOf(row), paddingTop: inPoints(row.above)} : null">
          <CodePicture v-if="row.tall" :kind="row.kind === 'code' ? 'barcode' : 'qrcode'" :text="row.text" bare :style="{height: inPoints(row.tall)}" /><p v-for="line in row.lines" :key="line">{{ line }}</p>
        </div>
      </template>
    </div>
    <ul v-if="label.off.length && !looking" class="st-label-off"><li v-for="(one, nth) in label.off" :key="nth" :data-part="one.at"><b>{{ one.name }}</b>{{ one.why }}</li></ul>
  </article>
</template>
