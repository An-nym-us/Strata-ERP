// A number that is typed in the panel, as its maker writes numbers, and kept as the server takes one: at most twelve digits and two decimals.
import { computed, ref, watch } from 'vue'

import { readNumber } from '@client/search/offers.js'
import { usualWays } from '@client/server/moments.js'

const TOO_MUCH = 1e12 // twelve digits are less
const isKeepable = (number) => number < TOO_MUCH && Number(number.toFixed(2)) === number

// `about()`: what the box is about; `kept()`: the number as it is kept; `keep(text)`: keeps another one; `isFine(number)`: whether it can be
// one here, null for an empty box, which is kept as ''. Gives { words, what stands in the box; isWrong, whether that cannot be kept;
// type(text); end(), once it is typed }.
export function useTypedNumber({ about, kept, keep, isFine }) {
  const typed = ref(null) // what stands in the box as long as it is no number that can be kept
  const isWrong = ref(false)
  const forget = () => {
    typed.value = null
    isWrong.value = false
  }
  watch(about, forget)
  const words = computed(() => typed.value ?? kept().replace('.', usualWays().decimal))
  const type = (text) => {
    const isEmpty = !text.trim()
    const number = isEmpty ? null : readNumber(text)
    typed.value = text
    isWrong.value = !(isEmpty ? isFine(null) : number !== null && isKeepable(number) && isFine(number))
    if (!isWrong.value) {
      keep(isEmpty ? '' : String(number))
    }
  }
  const end = () => {
    if (!isWrong.value) {
      typed.value = null
    }
  }
  return { words, isWrong, type, end }
}
