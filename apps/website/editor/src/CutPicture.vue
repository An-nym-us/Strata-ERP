<script>
// The window in which a part of a picture is cut out, turned, mirrored and set straight. The part becomes a picture of its own
// and the original stays: this window always opens with the whole of it, and with the frame where it was. The sums are in
// cutting.js, the drawing in pictures.js.
import { computed, onBeforeUnmount, onMounted, ref, shallowRef, watch } from 'vue'
import { DialogBox, PanelNumber, PanelPick, StudioIcon, attempt, same, t, useAdding, useSide } from 'studio-kit'

import OwnPicture from './OwnPicture.vue'
import SendingLines from './SendingLines.vue'
import { MOST_TILT, WHOLE, inRatio, isWhole, mirroredCut, moved, pulled, roundedCut, sizeOfCut, turnedCut, turnedSize } from './cutting.js'
import { pictureAddress } from './looks.js'
import { cutOut, cutsOf, drawCut, forgetPicture, keepPart, loadPicture, nameOf, originalOf, readAnew, tellOriginalGone } from './pictures.js'

const SHOWN = 1000 // dots of the longer side it is drawn with here
const NARROW = 400 // dots across: less than that looks blurred in most places of a page
const STEP = 10 // thousandths the frame goes with an arrow key
const ARROWS = { ArrowLeft: [-STEP, 0], ArrowRight: [STEP, 0], ArrowUp: [0, -STEP], ArrowDown: [0, STEP] }
const HANDLES = ['n', 'e', 's', 'w', 'ne', 'se', 'sw', 'nw'] // where the frame is pulled; the corners lie over the sides

// The frame as a finger, the pointer and the arrow keys move and pull it. `cut` is changed, the rest is asked: how large the
// picture is as it stands turned, the element it stands in, the ratio the frame has to keep, and whether nothing may change.
function useFrame({ cut, turned, stage, ratio, isBusy }) {
  let held = null // what a finger or the pointer holds, and from where on
  const hold = (event, handle) => {
    if (!held && !event.button && !isBusy()) {
      event.target.setPointerCapture(event.pointerId)
      held = { id: event.pointerId, handle, x: event.clientX, y: event.clientY, from: cut.value }
    }
  }
  const pull = (event) => {
    if (held && held.id === event.pointerId) {
      const box = stage.value.getBoundingClientRect()
      const [across, down] = [((event.clientX - held.x) * 1000) / box.width, ((event.clientY - held.y) * 1000) / box.height]
      cut.value = held.handle ? pulled(held.from, held.handle, across, down, ratio(), turned.value) : moved(held.from, across, down)
    }
  }
  const release = (event) => {
    if (held && held.id === event.pointerId) {
      held = null
    }
  }
  const told = ref('') // where the frame is, read out after each key
  const press = (event) => {
    const step = ARROWS[event.key]
    if (!step || isBusy()) {
      return
    }
    event.preventDefault()
    cut.value = event.shiftKey ? pulled(cut.value, 'se', ...step, ratio(), turned.value) : moved(cut.value, ...step)
    const { x, y, w, h } = cut.value
    told.value = t('{0} percent wide, {1} high, {2} from the left, {3} from the top', ...[w, h, x, y].map((share) => Math.round(share / 10)))
  }
  return { hold, pull, release, press, told }
}

// The original of a picture, `seen` once it is there to be drawn, and the frame round the part this picture is of it.
function useOriginal({ site, props, emit }) {
  const { picture } = props
  const first = originalOf(site.own, picture)
  const original = shallowRef(first)
  const cut = ref(first.id === picture.id ? { ...WHOLE } : { ...WHOLE, ...picture.cut })
  const seen = shallowRef(null)
  const load = async () => (seen.value = await loadPicture(pictureAddress(site.theme(), nameOf(original.value), site.own), original.value.name))
  // Where a colleague deleted the original since the pictures were read, this one is a whole picture now.
  const loadAnew = async (failure) => {
    await readAnew(site)
    const now = site.own.find((one) => one.id === picture.id)
    if (!now || originalOf(site.own, now).id === original.value.id) {
      throw failure
    }
    original.value = now
    cut.value = { ...WHOLE }
    await load()
    tellOriginalGone()
  }
  const open = async () => {
    try {
      await load().catch(loadAnew)
    } catch (failure) {
      emit('close')
      throw failure
    }
  }
  onMounted(() => attempt(open))
  return { original, cut, seen }
}

// The shapes the frame can be made to keep, to choose from, and how many times as wide as high each is; 0 for any. The one the
// picture stands in on the page is among them where the page shows it.
function shapesFor({ site, props }) {
  const onPage = site.shapeOnPage ? site.shapeOnPage(nameOf(props.picture)) : 0
  const ratios = { free: 0, page: onPage, square: 1, four: 4 / 3, three: 3 / 2, wide: 16 / 9, upright: 3 / 4 }
  const SHAPES = [['free', t('Free')], ...(onPage ? [['page', t('As it stands on the page')]] : []), ['square', t('Square')], ['four', '4 : 3'], ['three', '3 : 2'], ['wide', t('Wide, 16 : 9')], ['upright', t('Upright, 3 : 4')]]
  return { ratios, SHAPES }
}

// The shape the frame has to keep, and what is done to the picture below it. The frame is fitted to its shape from the one
// somebody left there: fitted from the one that was fitted last, it would get smaller with every turn.
function useShape({ cut, seen, ratios }) {
  const shape = ref('free')
  const ratio = () => ratios[shape.value]
  let chosen = null // the frame as somebody left it
  let fitted = null // what became of it in its shape
  const change = (how, ...more) => {
    chosen = how(ratio() && cut.value === fitted ? chosen : cut.value, ...more)
    cut.value = inRatio(chosen, ratio(), turnedSize(seen.value, chosen.turn))
    fitted = cut.value
  }
  const setShape = (name) => {
    shape.value = name
    change((frame) => frame)
  }
  const beginAnew = () => {
    shape.value = 'free'
    change(() => ({ ...WHOLE }))
  }
  return { shape, ratio, change, setShape, beginAnew }
}

// What was cut out of the original before, and making one more picture of what is under the frame.
function useParts({ site, original, cut, seen, emit }) {
  const rounded = computed(() => roundedCut(cut.value))
  const isBlurred = computed(() => !isWhole(rounded.value) && sizeOfCut(seen.value, rounded.value)[0] < NARROW)
  const cuts = computed(() => cutsOf(site.own, original.value))
  const finish = (name) => {
    emit('chosen', name)
    emit('close')
  }
  const readying = ref(false)
  const adding = useAdding(async (sent) => finish(await keepPart(site, sent, original.value, rounded.value)))
  const busy = computed(() => readying.value || adding.jobs.length > 0) // nothing is changed while it is on its way
  let isClosed = false
  // The whole picture is the original, and a part that was cut out before is there already.
  const use = () => {
    const there = isWhole(rounded.value) ? original.value : cuts.value.find((one) => same(one.cut, rounded.value))
    if (there) {
      return finish(nameOf(there))
    }
    return attempt(async () => {
      readying.value = true
      try {
        const part = await cutOut(seen.value, rounded.value, original.value.name)
        if (!isClosed) {
          adding.add([part])
        }
      } finally {
        readying.value = false
      }
    })
  }
  const forget = (one) => forgetPicture(site, one)
  // Who closes the window has changed their mind, also while the part is still being made ready.
  onBeforeUnmount(() => {
    isClosed = true
    const jobs = [...adding.jobs]
    jobs.forEach(adding.drop)
  })
  return { isBlurred, cuts, finish, adding, busy, use, forget }
}

export default {
  name: 'CutPicture',
  components: { DialogBox, OwnPicture, PanelNumber, PanelPick, SendingLines, StudioIcon },
  props: { picture: Object },
  emits: ['chosen', 'close'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const { original, cut, seen } = useOriginal({ site, props, emit })
    const { isBlurred, cuts, finish, adding, busy, use, forget } = useParts({ site, original, cut, seen, emit })
    const canvas = ref(null)
    const stage = ref(null)
    const turned = computed(() => turnedSize(seen.value, cut.value.turn))
    const look = computed(() => ({ '--wide': turned.value.width / turned.value.height }))
    const place = computed(() => {
      const { x, y, w, h } = cut.value
      return { left: `${x / 10}%`, top: `${y / 10}%`, width: `${w / 10}%`, height: `${h / 10}%` }
    })
    // Only what is under the frame is drawn anew, not the frame.
    const draw = ([shown, turn, tilt, mirrored]) => shown && drawCut(shown, seen.value, { ...WHOLE, turn, tilt, mirrored }, SHOWN)
    watch([canvas, ...['turn', 'tilt', 'mirrored'].map((key) => () => cut.value[key])], draw, { flush: 'post' })

    // ---- the frame ----

    const { ratios, SHAPES } = shapesFor({ site, props })
    const { shape, ratio, change, setShape, beginAnew } = useShape({ cut, seen, ratios })
    const { hold, pull, release, press, told } = useFrame({ cut, turned, stage, ratio, isBusy: () => busy.value })

    // ---- turning ----

    const isStill = matchMedia('(prefers-reduced-motion: reduce)').matches
    const comeFrom = (transform) => isStill || canvas.value?.animate([{ transform }, { transform: 'none' }], { duration: 260, easing: 'cubic-bezier(.2, .7, .2, 1)' })
    const turn = (to) => {
      change(turnedCut, to)
      comeFrom(`rotate(${to * -90}deg) scale(.7)`)
    }
    const mirror = () => {
      change(mirroredCut)
      comeFrom('scaleX(-1)')
    }
    const lean = (tilt) => change((now) => ({ ...now, tilt }))

    return { isBlurred, cuts, finish, adding, busy, use, forget, hold, pull, release, press, told, original, cut, seen, canvas, stage, look, place, SHAPES, HANDLES, MOST_TILT, shape, setShape, turn, mirror, lean, beginAnew, nameOf, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Cut or turn')" @close="$emit('close')">
    <p v-if="!seen" class="st-hint">{{ t('One moment…') }}</p>
    <div v-else class="ws-cut">
      <div ref="stage" class="ws-cut-stage" :class="{busy}" :style="look">
        <div class="ws-cut-seen"><canvas ref="canvas" /><i :style="place" /></div>
        <div class="ws-cut-frame" :style="place" tabindex="0" role="application" :aria-label="t('The part that is kept. The arrow keys move it, and change its size while Shift is held.')" @pointerdown="hold($event, '')" @pointermove="pull" @pointerup="release" @pointercancel="release" @keydown="press"><i v-for="handle in HANDLES" :key="handle" :class="handle" @pointerdown.stop="hold($event, handle)" /></div>
      </div>
      <output class="ws-unseen">{{ told }}</output>
      <p class="st-hint">{{ t('Move the frame over what is to stay, and pull at its corners. The whole picture is kept: you can come back to it.') }}</p>
      <fieldset :disabled="busy">
        <div class="ws-buttons"><button type="button" class="st-button" @click="turn(-1)"><StudioIcon name="turnleft" />{{ t('Turn left') }}</button><button type="button" class="st-button" @click="turn(1)"><StudioIcon name="turnright" />{{ t('Turn right') }}</button><button type="button" class="st-button" @click="mirror"><StudioIcon name="mirror" />{{ t('Mirror') }}</button><button type="button" class="quiet st-button" @click="beginAnew">{{ t('Start again') }}</button></div>
        <PanelNumber slides unit="°" :label="t('Set it straight')" :least="-MOST_TILT" :most="MOST_TILT" :model-value="cut.tilt" @update:model-value="lean" />
        <PanelPick listed :label="t('Shape of the part')" :choices="SHAPES" :hint="shape === 'page' ? t('Its shape as you see the page now. On other screens it can be another one, and what does not fit is left out there.') : ''" :model-value="shape" @update:model-value="setShape" />
        <div v-if="cuts.length" class="st-row"><span class="st-label">{{ t('What you cut out of it before') }}</span>
          <div class="ws-arts"><OwnPicture v-for="one in cuts" :key="one.id" :picture="one" :chosen="one.id === picture.id" @choose="finish(nameOf(one))" @forget="forget(one)" /></div></div>
      </fieldset>
      <p v-if="isBlurred" class="st-warning">{{ t('This part is small and may look blurred.') }}</p>
      <SendingLines :adding="adding" />
    </div>
    <template #foot><button type="button" class="btn" @click="$emit('close')">{{ t('Cancel') }}</button><button type="button" class="btn primary" :disabled="!seen || busy" @click="use">{{ t('Use this part') }}</button></template>
  </DialogBox>
</template>
