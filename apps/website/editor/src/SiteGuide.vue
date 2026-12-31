<script>
// The questions to a first website, in four steps: what it is for, what it is called, how it looks, which pages it has. Beside them
// it grows as a picture (SitePicture.vue). What is made of the answers is said in first-site.js; making-site.js makes it, as drafts.
import { computed, onMounted, reactive, ref, watch } from 'vue'
import { DialogBox, PanelSwitch, PanelText, StudioIcon, ask, attempt, focus, session, submitForm, sure, t, useSide } from 'studio-kit'

import CompanyLogo from './CompanyLogo.vue'
import LookTiles from './LookTiles.vue'
import PictureChoice from './PictureChoice.vue'
import SitePicture from './SitePicture.vue'
import { leftOutOf, pagesFor, pagesFrom, sharedFrom } from './first-site.js'
import { WHERE_KEEPING_IS_SET } from './legal-pages.js'
import { mailLink, phoneLink } from './links.js'
import { LOOKS, pictureAddress } from './looks.js'
import { makerOf, readShared } from './making-site.js'
import { MOST_ENTRIES } from './menu-lines.js'
import { isUnknown } from './pictures.js'
import { TRADES, tradeOf } from './trades.js'

const LAST = 3
const STEPS = [t('What is it for?'), t('What is it called?'), t('How does it look?'), t('Which pages?')]
const HOME = 'home'

// The name of the company somebody works in, the first where they work in several.
function companyName() {
  const { companies = [], allowed_company_ids: working = [] } = session.user || {}
  return companies.find(({ id }) => id === working[0])?.name || ''
}
const lookOf = (key) => LOOKS.find(({ theme }) => theme.look === key).theme
const tilesOf = () => TRADES.map(({ key, label, hint, look, art }) => ({ key, label, hint, picture: pictureAddress(lookOf(look), art), isQuiet: key === 'other' }))

export default {
  name: 'SiteGuide',
  directives: { focus },
  components: { CompanyLogo, DialogBox, LookTiles, PanelSwitch, PanelText, PictureChoice, SitePicture, StudioIcon },
  props: { fresh: Boolean }, // nobody has touched the website yet
  emits: ['close', 'made'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const step = ref(0)
    const isTaken = ref(false) // somebody made a page while the questions were answered
    const isFresh = computed(() => props.fresh && !isTaken.value)
    const tickedPages = () => pagesFor('').filter(({ key, isTicked }) => isTicked && (isFresh.value || key !== HOME)).map(({ key }) => key)
    const unanswered = () => ({ trade: '', name: companyName(), line: '', street: '', town: '', phone: '', email: '', hours: '', look: tradeOf('').look, logo: '', pages: tickedPages(), takesOver: isFresh.value })
    const answers = reactive(unanswered())
    const atFirst = JSON.stringify(answers)
    const leave = async () => {
      if (JSON.stringify(answers) === atFirst || (await sure(t('Leave the questions? What you answered is gone.'), t('Leave')))) {
        emit('close')
      }
    }

    // A logo that is deleted is chosen no longer: the server takes no page that has it.
    watch(() => site.own, (own, before) => {
      if (isUnknown(own, answers.logo) && !isUnknown(before, answers.logo)) {
        answers.logo = ''
      }
    })

    // What every page shares as it is: a website that is there already only gets ways to the new pages.
    const former = ref(null)
    const readFormer = async () => {
      former.value = site.address ? site.draft.shared.content : (await readShared()).content
    }
    onMounted(() => attempt(async () => {
      if (!site.kit.fonts.length) {
        Object.assign(site, { kit: await ask('/api/website/kit') }) // no page was opened yet
      }
      if (!isFresh.value) {
        await readFormer()
      }
    }))

    const choose = (trade) => {
      if (answers.look === tradeOf(answers.trade).look) {
        answers.look = tradeOf(trade).look // a look that was chosen stays
      }
      answers.trade = trade
      step.value = 1
    }
    const hasLeft = reactive({ phone: false, email: false }) // a box is only spoken of once somebody is done with it
    const phoneHint = computed(() => (hasLeft.phone && answers.phone.trim() && !phoneLink(answers.phone) ? t('This does not look like a telephone number.') : ''))
    const emailHint = computed(() => (hasLeft.email && answers.email.trim() && !mailLink(answers.email) ? t('This does not look like an e-mail address.') : ''))
    const offered = computed(() => pagesFor(answers.trade))
    const has = (page) => answers.pages.includes(page.key)
    const tick = (page, on) => (answers.pages = on ? [...answers.pages, page.key] : answers.pages.filter((key) => key !== page.key))
    const isForTheLaw = computed(() => offered.value.some((page) => page.isLegal && has(page)))

    // The picture: the front page, and in the last step whichever is chosen. The addresses are not known yet; none is seen in it.
    const isLast = computed(() => step.value === LAST)
    const paths = Object.fromEntries(pagesFor('').map(({ key }) => [key, key]))
    const drawn = computed(() => {
      const isAll = isLast.value && answers.pages.length > 0
      const pages = pagesFrom({ ...answers, pages: isAll ? answers.pages : [...answers.pages, HOME] }, paths, { bringsLists: Boolean(site.kit.parts?.length) })
      return isAll ? pages : pages.filter(({ key }) => key === HOME)
    })
    const shared = computed(() => sharedFrom(answers, paths, former.value || {}))
    const leftOut = computed(() => (answers.takesOver || !former.value ? [] : leftOutOf(former.value.menu, answers, paths)))

    const making = reactive({ busy: false, problem: '' })
    const now = ref('') // what is being made
    const make = makerOf(site, (name) => (now.value = name))
    const refused = (failure) => {
      if (failure.isNoLongerFresh) {
        isTaken.value = true
        Object.assign(answers, { takesOver: false, pages: answers.pages.filter((key) => key !== HOME) })
        attempt(readFormer)
      }
      site.readPages().catch(() => []) // what was made stands in the list
    }
    const makeAll = () => submitForm(making, async () => emit('made', await make({ ...answers }, isFresh.value)), refused)

    const mayGoOn = computed(() => !making.busy && [Boolean(answers.trade), Boolean(answers.name.trim()), true, answers.pages.length > 0][step.value])
    const onward = computed(() => (isLast.value ? (making.problem ? t('Try again') : t('Make my website')) : t('Next')))
    const goOn = () => {
      if (!mayGoOn.value) {
        return null
      }
      if (isLast.value) {
        return makeAll()
      }
      step.value += 1
      return null
    }
    return { answers, choose, drawn, emailHint, former, goOn, has, hasLeft, HOME, isForTheLaw, isFresh, isLast, leave, leftOut, lookOf, making, mayGoOn, MOST_ENTRIES, now, offered, onward, phoneHint, shared, site, step, STEPS, tick, tiles: tilesOf(), tradeOf, WHERE_KEEPING_IS_SET, t }
  },
}
</script>

<template>
  <DialogBox :title="STEPS[step]" wide tall :busy="making.busy" @close="leave">
    <div class="ws-guide">
      <ol class="st-steps"><li v-for="(words, nth) in STEPS" :key="words" :class="{on: nth === step, done: nth < step}" :aria-current="nth === step ? 'step' : null"><i><StudioIcon v-if="nth < step" name="tick" :size="12" /><template v-else>{{ nth + 1 }}</template></i><span>{{ words }}</span></li></ol>
      <div class="ws-guide-asks">
        <div v-if="step === 0" class="st-page ws-trades"><button v-for="tile in tiles" :key="tile.key" type="button" :class="{on: answers.trade === tile.key, quiet: tile.isQuiet}" :aria-pressed="answers.trade === tile.key" @click="choose(tile.key)"><img v-if="!tile.isQuiet" :src="tile.picture" alt=""><b>{{ tile.label }}</b><small>{{ tile.hint }}</small></button></div>
        <div v-else-if="step === 1" class="st-page">
          <label class="st-row"><span class="st-label">{{ t('Name') }}</span><input v-model="answers.name" v-focus type="text" maxlength="60" @focus.once="$event.target.select()" @keydown.enter="goOn"></label>
          <PanelText v-model="answers.line" :label="t('One sentence about it')" :placeholder="tradeOf(answers.trade).line" :most="160" />
          <p class="st-hint">{{ t('What you leave out you can add later. Everybody can read it once you publish.') }}</p>
          <div class="ws-guide-pair"><PanelText v-model="answers.street" :label="t('Street and number')" :most="100" /><PanelText v-model="answers.town" :label="t('Postcode and town')" :most="100" /></div>
          <div class="ws-guide-pair"><PanelText v-model="answers.phone" :label="t('Telephone')" :most="40" :hint="phoneHint" @typed="hasLeft.phone = true" /><PanelText v-model="answers.email" :label="t('E-mail')" :most="100" :hint="emailHint" @typed="hasLeft.email = true" /></div>
          <p class="st-hint">{{ t('Please type these: they are not taken from your company’s data.') }}</p>
          <PanelText v-model="answers.hours" long :label="t('Open')" :placeholder="t('Monday to Friday: 9 – 18')" :most="300" :hint="t('One line for each.')" />
        </div>
        <!-- It stays there once it was seen: a picture on its way would be lost with it. -->
        <div v-if="step >= 2" v-show="step === 2" class="st-page">
          <LookTiles :theme="lookOf(answers.look)" @chosen="answers.look = $event.look" />
          <CompanyLogo v-model="answers.logo" />
          <PictureChoice v-model="answers.logo" none only-added :label="t('Your logo')" :hint="t('Without one your name stands there.')" />
        </div>
        <div v-if="isLast" class="st-page">
          <template v-if="!isFresh"><p class="st-hint">{{ t('Your {0} pages stay as they are. These come beside them.', site.pages.length) }}</p>
            <PanelSwitch v-model="answers.takesOver" :label="t('Give every page the new look, header, menu and footer')" :hint="answers.takesOver ? t('Your look, header, menu and footer are replaced in your draft. Visitors see it when you publish; the history keeps the old one.') : ''" /></template>
          <fieldset v-for="page in offered" :key="page.key" class="ws-guide-tick" :disabled="isFresh && page.key === HOME"><PanelSwitch :label="page.name" :hint="page.isLegal ? t('At the foot of every page') : ''" :model-value="has(page)" @update:model-value="tick(page, $event)" /></fieldset>
          <p v-if="isForTheLaw" class="st-hint">{{ t('Those at the foot have places in brackets to fill in. Take out what does not fit you, and have somebody who knows the law read them before you publish.') }}</p>
          <p v-if="answers.pages.includes('privacy')" class="st-hint">{{ WHERE_KEEPING_IS_SET }}</p>
          <p v-if="leftOut.length" class="st-warning">{{ t('The menu holds {0} entries. There is no room in it for: {1}', MOST_ENTRIES, leftOut.join(', ')) }}</p>
          <p class="st-deed">{{ t('This makes {0} pages as drafts. Nobody else sees them.', answers.pages.length) }}</p>
          <p v-if="making.busy" class="st-hint" role="status">{{ t('Making {0}…', now) }}</p>
          <p v-if="making.problem" class="st-warning" role="alert">{{ making.problem }}</p>
        </div>
      </div>
      <SitePicture v-if="isFresh || former" :pages="drawn" :shared="shared" :chooses="isLast" />
    </div>
    <template #foot>
      <button type="button" class="btn" :disabled="making.busy" @click="step ? step -= 1 : leave()">{{ step ? t('Back') : t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="!mayGoOn" @click="goOn">{{ onward }}</button>
    </template>
  </DialogBox>
</template>
