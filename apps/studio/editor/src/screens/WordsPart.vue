<script>
// The words of a printed document as they look on paper: a paragraph, a heading, or a list with a point for each line (runs.js).
import { computed } from 'vue'
import { isPoints } from './runs.js'

const SIZES = { small: '.85em', normal: '1em', large: '1.25em', larger: '1.6em', largest: '2.1em' }
const SIDES = { left: 'left', middle: 'center', right: 'right' } // of the paper, whichever way the words are read
const styleOf = ({ size, color, ground, align }) => ({ fontSize: SIZES[size], color, background: ground, textAlign: SIDES[align] })

export default {
  name: 'WordsPart',
  props: { part: Object, nothing: String },

  setup(props, { expose }) {
    expose({})
    const styleOfRun = (run) => ({ ...styleOf(run), fontWeight: run.bold ? 700 : undefined, fontStyle: run.italic ? 'italic' : undefined, textDecoration: run.underlined ? 'underline' : undefined })
    // Each point with its runs, without the empty ones, which are not printed.
    const points = computed(() => {
      const lines = [[]]
      for (const run of props.part.runs) {
        run.text.split('\n').forEach((text, nth) => {
          if (nth) {
            lines.push([])
          }
          lines.at(-1).push({ ...run, text })
        })
      }
      return lines.filter((runs) => runs.some((run) => run.text.trim()))
    })
    return { styleOf, styleOfRun, points, isPoints }
  },
}
</script>

<template>
  <component :is="part.tag" v-if="isPoints(part.tag)" class="st-points"><li v-for="(point, nth) in points" :key="nth"><span v-for="(run, at) in point" :key="at" :style="styleOfRun(run)">{{ run.text }}</span></li></component>
  <p v-else class="st-words" :class="part.tag" :style="styleOf(part.looks)"><span v-for="(run, at) in part.runs" :key="at" :style="styleOfRun(run)">{{ run.text }}</span><template v-if="part.empty">{{ nothing }}</template></p>
</template>
