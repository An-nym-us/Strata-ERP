<script>
// What the home screen shows behind the apps: the moving waves of dots (waves.js; kept under the kind 'fluid'), a picture that comes with the client, one
// of the company's, or nothing. `look` is as the server sends it (settings.home): { kind, picture, colours, speed,
// follows_mouse }.
import { onBeforeUnmount, ref, watch } from 'vue'

import { addressOf } from '../files/files.js'
import { startWaves } from './waves.js'

// The pictures that come with the client (public/backgrounds), by the kind that names them.
export const builtInPictures = ['strata', 'copper_glow', 'dusk']
export const builtInAddress = (kind) => `/backgrounds/${kind}.jpg`

export default {
  name: 'HomeBackground',
  props: { look: { type: Object, default: null } },

  setup(props, { expose }) {
    expose({})
    const canvas = ref(null)
    const without = ref(false) // no WebGL here: a still gradient shows instead
    let waves = null
    const choiceOf = (look) => ({ colours: look.colours, speed: look.speed, followsMouse: look.follows_mouse })
    const stop = () => {
      if (waves) {
        waves.stop()
        waves = null
      }
    }
    watch(
      [() => props.look, canvas],
      ([look, drawn]) => {
        if (!look || look.kind !== 'fluid' || !drawn) {
          stop()
          return
        }
        if (waves) {
          waves.change(choiceOf(look))
          return
        }
        waves = startWaves(drawn, choiceOf(look))
        without.value = !waves
      },
      { deep: true, flush: 'post' },
    )
    onBeforeUnmount(stop)
    const pictureAddress = (look) => `url("${builtInPictures.includes(look.kind) ? builtInAddress(look.kind) : addressOf({ id: look.picture }, 'show')}")`
    const isPicture = (look) => builtInPictures.includes(look.kind) || (look.kind === 'picture' && look.picture)
    return { canvas, without, pictureAddress, isPicture }
  },
}
</script>

<template>
  <div v-if="look && look.kind !== 'plain'" class="home-background" :class="{'is-still': look.kind === 'fluid' && without}" aria-hidden="true">
    <canvas v-if="look.kind === 'fluid' && !without" ref="canvas" class="home-waves" />
    <div v-else-if="isPicture(look)" :key="pictureAddress(look)" class="home-picture" :style="{backgroundImage: pictureAddress(look)}" />
  </div>
</template>
