<script>
// Files that are held over the page and let go there: the picture one would take the place of, or the place it would get as a new
// one, and how far those are that were let go (picture-drops.js). `seen` is what the canvas draws from, `page` what usePage() gives
// (on-the-page.js). A file that misses is held back here too: the browser would open it in the place of the editor.
import { computed, onBeforeUnmount, onMounted } from 'vue'
import { notify, t, useSide } from 'studio-kit'

import SendingLines from './SendingLines.vue'
import { styleOf } from './on-the-page.js'
import { boxOfGoing, usePlaces } from './picture-places.js'
import { picturesAmong } from './pictures.js'

const ROOM = { wide: 240, high: 60 } // pixels that words about a place need

const holdsFiles = (event) => [...(event.dataTransfer?.types || [])].includes('Files')
// Heard by the whole window from the first page on for as long as Studio is open, also while a page is only looked at.
const keepEditor = (event) => holdsFiles(event) && event.preventDefault()

export default {
  name: 'PictureDrops',
  components: { SendingLines },
  props: { seen: Object, page: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const { place, hold, leave } = usePlaces(site, props)
    let isOurs = false // what is dragged is a picture of the editor itself, which some browsers tell as a file
    const isMeant = (event) => holdsFiles(event) && !isOurs && !site.looking && !site.language // nothing is changed on what is looked at

    // What gets a picture is picked at once: one sees what is about to change.
    function pickPlace({ owner = {}, section }) {
      const home = owner.item ? props.seen.sections.find(({ items }) => items.some(({ id }) => id === owner.item))?.id : section
      if (owner.entry || owner.part) {
        site.pickPart(owner.part || 'header', owner.entry)
      } else if (home) {
        site.pick(home, owner.item)
      }
    }
    function drop(event) {
      // What took it already, as the list of pictures in the panel does, says so. A window over the page has places of its own.
      if (!isMeant(event) || event.defaultPrevented || event.target.closest?.('.dialog')) {
        leave()
        return
      }
      hold(event)
      const target = place.value?.target
      const { files } = event.dataTransfer
      leave()
      if (!target) {
        notify(t('Drop it on a section.'), 'warning')
        return
      }
      const [picture] = picturesAmong(files)
      if (picture) {
        if (files.length > 1) {
          notify(t('One picture at a time here.'), 'warning')
        }
        pickPlace(target)
        site.bringPicture(picture, target)
      }
    }

    // Where words about a place stand: at the place, but with room enough over a small picture, and within the page where the place
    // reaches beyond its end.
    function roomAt({ left, top, right, bottom }) {
      const { width, height } = props.page.inSight()
      const wide = Math.max(ROOM.wide, right - left)
      const [begin, above] = [Math.max(0, Math.min(left, width - wide)), Math.max(0, Math.min(top, height - ROOM.high))]
      return { left: begin, top: above, right: begin + wide, bottom: Math.max(above + ROOM.high, Math.min(bottom, height)) }
    }
    // Those on their way, each where it will stand, or at the top of what is in sight where that place is not seen now.
    const going = computed(() => site.bringing.map((one) => {
      const { width, top } = props.page.inSight()
      return { ...one, box: roomAt(boxOfGoing(props, one.target, one.target.owner && site.pathNow(one)) || { left: 0, right: width, top, bottom: top }) }
    }))

    const listening = new AbortController()
    onMounted(() => {
      const work = {
        dragstart: () => (isOurs = true),
        dragend: () => (isOurs = false),
        dragover: (event) => isMeant(event) && hold(event),
        dragleave: (event) => event.relatedTarget || leave(),
        drop,
      }
      Object.entries(work).forEach(([name, does]) => document.addEventListener(name, does, { signal: listening.signal }))
      addEventListener('dragover', keepEditor)
      addEventListener('drop', keepEditor)
    })
    onBeforeUnmount(() => {
      listening.abort()
      leave()
    })
    return { place, going, roomAt, styleOf, t }
  },
}
</script>

<template>
  <template v-if="place"><div v-if="place.target" class="ws-drop" :style="styleOf(place.box)" /><div class="ws-drop-said" aria-hidden="true" :style="styleOf(roomAt(place.box))"><b>{{ place.said }}</b></div></template>
  <div v-for="one in going" :key="one.key" class="ws-arriving" :style="styleOf(one.box)" role="status" @pointerdown.stop @click.stop @dblclick.stop>
    <div><p v-if="!one.adding.jobs.length" class="st-hint">{{ t('One moment…') }}</p><SendingLines :adding="one.adding" /></div></div>
</template>
