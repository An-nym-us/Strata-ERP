<script>
// The edit panel of the home screen's background: the moving waves (their colours, speed, and whether it follows the
// mouse), nothing, or one of the company's pictures, or as the company has it. What is picked shows at once behind
// the panel (`preview`); Save keeps it in the person's own settings (res.users.settings), Cancel goes back.
import { computed, onMounted, reactive, ref } from 'vue'

import { addressOf } from '../files/files.js'
import { api, session } from '../server/api.js'
import { attempt, flashSaved, settingsChanged } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { waveColours } from './waves.js'
import { builtInAddress, builtInPictures } from './HomeBackground.vue'

export default {
  name: 'HomeLook',
  emits: ['preview', 'close'],

  setup(_, { emit, expose }) {
    expose({})
    const {home} = session.user.settings
    const picked = reactive({
      kind: home.own_kind || '',
      picture: home.own_picture_id || home.company_picture_id || null,
      colours: home.colours,
      speed: home.speed,
      follows_mouse: home.follows_mouse,
    })
    const pictures = ref([])
    const busy = ref(false)
    const isPictureKind = (kind) => kind === 'picture' || builtInPictures.includes(kind)
    const kinds = [
      { key: '', label: t('As my company has it') },
      { key: 'fluid', label: t('Moving waves') },
      { key: 'pictures', label: t('Picture') },
      { key: 'plain', label: t('Plain') },
    ]
    const pictureNames = { strata: t('Rock strata'), copper_glow: t('Copper glow'), dusk: t('Dusk') }
    const kindOn = (key) => (key === 'pictures' ? isPictureKind(picked.kind) : picked.kind === key)
    // What the screen would show with this choice, in the shape the server sends it (picture: the file's id).
    const look = computed(() => {
      const kind = picked.kind || home.company_kind || 'fluid'
      const chosen = pictures.value.find((one) => one.id === (picked.kind ? picked.picture : home.company_picture_id))
      if (builtInPictures.includes(kind)) {
        return { ...picked, kind, picture: null }
      }
      const picture = chosen && chosen.image ? chosen.image.id : null
      return { ...picked, kind: kind === 'picture' && !picture ? 'fluid' : kind, picture }
    })
    const show = () => emit('preview', look.value)
    const choose = (what, value) => {
      picked[what] = value
      show()
    }
    const chooseKind = (key) => choose('kind', key === 'pictures' ? (isPictureKind(picked.kind) ? picked.kind : 'strata') : key)
    const choosePicture = (id) => {
      picked.picture = id
      choose('kind', 'picture')
    }
    const speeds = [{ key: 'calm', label: t('Calm') }, { key: 'normal', label: t('Normal') }, { key: 'lively', label: t('Lively') }]
    const colourNames = { dreaming: t('Dreaming City'), copper: t('Copper'), ocean: t('Ocean'), aurora: t('Aurora') }
    const swatch = (key) => `linear-gradient(135deg, ${waveColours[key].map((part) => `rgb(${part.map((one) => Math.round(one * 255)).join(',')})`).join(', ')})`
    onMounted(async () => {
      await attempt(async () => {
        // asked once: the panel is open for moments, and what is picked is checked again when it is saved
        pictures.value = (await api.model('res.company.background', 'search', { domain: [], fields: ['name', 'image'] })).records
      })
      show()
    })
    async function save() {
      busy.value = true
      await attempt(async () => {
        await api.model('res.users.settings', 'call/set_values', { args: [{
          own_home_background: picked.kind || null, // empty: as the company has it
          own_home_picture_id: picked.kind === 'picture' ? picked.picture : null,
          home_fluid_colours: picked.colours,
          home_fluid_speed: picked.speed,
          home_fluid_follows_mouse: picked.follows_mouse,
        }] })
        await settingsChanged()
        flashSaved()
        emit('close')
      })
      busy.value = false
    }
    const cancel = () => {
      emit('preview', null)
      emit('close')
    }
    return { home, picked, pictures, busy, kinds, speeds, colourNames, swatch, choose, save, cancel, addressOf, t,
             isPictureKind, pictureNames, kindOn, chooseKind, choosePicture, builtInAddress }
  },
}
</script>

<template>
  <aside class="home-look" role="dialog" :aria-label="t('Home screen background')">
    <h2 class="home-look-title">{{ t('Home screen background') }}</h2>
    <p v-if="home.forced" class="muted">{{ t('Your company shows everyone the same background.') }}</p>
    <template v-else>
      <div class="home-look-kinds" role="radiogroup" :aria-label="t('Background')">
        <button v-for="kind in kinds" :key="kind.key" type="button" class="chip" role="radio" :aria-checked="kindOn(kind.key)" :class="{on: kindOn(kind.key)}" @click="chooseKind(kind.key)">{{ kind.label }}</button>
      </div>
      <div v-if="isPictureKind(picked.kind)" class="home-look-pictures">
        <button v-for="(name, key) in pictureNames" :key="key" type="button" class="home-look-picture" :class="{on: picked.kind === key}" :title="name" :aria-pressed="picked.kind === key" @click="choose('kind', key)">
          <img :src="builtInAddress(key)" :alt="name" loading="lazy" draggable="false">
        </button>
        <button v-for="one in pictures" :key="one.id" type="button" class="home-look-picture" :class="{on: picked.kind === 'picture' && picked.picture === one.id}" :title="one.name" :aria-pressed="picked.kind === 'picture' && picked.picture === one.id" @click="choosePicture(one.id)">
          <img v-if="one.image" :src="addressOf(one.image, 'small')" :alt="one.name" loading="lazy" draggable="false">
        </button>
      </div>
      <template v-if="picked.kind === 'fluid' || !picked.kind && (home.company_kind || 'fluid') === 'fluid'">
        <h3 class="home-look-sub">{{ t('Colours') }}</h3>
        <div class="home-look-swatches" role="radiogroup" :aria-label="t('Colours')">
          <button v-for="(name, key) in colourNames" :key="key" type="button" class="home-look-swatch" role="radio" :aria-checked="picked.colours === key" :class="{on: picked.colours === key}" :style="{background: swatch(key)}" :title="name" @click="choose('colours', key)"><span>{{ name }}</span></button>
        </div>
        <h3 class="home-look-sub">{{ t('Speed') }}</h3>
        <div class="home-look-kinds" role="radiogroup" :aria-label="t('Speed')">
          <button v-for="speed in speeds" :key="speed.key" type="button" class="chip" role="radio" :aria-checked="picked.speed === speed.key" :class="{on: picked.speed === speed.key}" @click="choose('speed', speed.key)">{{ speed.label }}</button>
        </div>
        <label class="home-look-check"><input type="checkbox" :checked="picked.follows_mouse" @change="choose('follows_mouse', $event.target.checked)"> {{ t('The waves follow the mouse') }}</label>
      </template>
    </template>
    <div class="home-look-buttons">
      <button v-if="!home.forced" class="btn primary" type="button" :disabled="busy" @click="save">{{ t('Save') }}</button>
      <button class="btn" type="button" @click="cancel">{{ home.forced ? t('Close') : t('Cancel') }}</button>
    </div>
  </aside>
</template>
