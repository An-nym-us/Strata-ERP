// The kinds of pieces a page is made of: what each is called, how large a new one is and what it holds, and what of it the
// panel asks for (PieceField.vue). What a piece may hold is the server's to say (Pieces.cpp).
import { t } from 'studio-kit'

import { FITS, GAPS, SIZES, TINTS, leadsToPage } from './choices.js'
import { MOST_STEPS, followRules, isStep, sentenceOf } from './form-rules.js'

export const words = (text) => [{ t: text }]

// ---- what is asked for ----

const text = (key, label, more = {}) => ({ kind: 'text', key, label, ...more })
const link = (none = t('Nowhere')) => ({ kind: 'link', key: 'to', label: t('Leads to'), none })
const flag = (key, label, hint = '') => ({ kind: 'flag', key, label, hint })
const picture = (key = 'art', label = t('Picture'), none = true) => ({ kind: 'picture', key, label, none })
const number = (key, label, most) => ({ kind: 'number', key, label, most })
// `usual`: what counts where nothing is said, the first choice the server knows.
const pick = (key, label, usual, choices, more = {}) => ({ kind: 'pick', key, label, usual, choices, ...more })
// Asked for under "More" (MorePart.vue), as few people need it.
const rare = (field) => ({ ...field, rare: true })
// What came later than the first pages: where it says the usual, the piece says nothing at all (PieceField.vue), as those do.
const later = (field) => ({ ...field, leaves: true })
const sign = (key = 'icon', label = t('Sign')) => ({ kind: 'icon', key, label })
// `line`: what each line is asked. `many`: several pictures can be added at once. `enters`: false where Enter makes no new line while
// one types on the page.
const list = (label, line, fresh, most = 40) => ({ kind: 'list', key: 'list', label, line, fresh, most })

const ALIGN = pick('align', t('Stands'), 'left', [['left', t('Left')], ['middle', t('In the middle')], ['right', t('Right')]])
const FILL = pick('fill', t('Colour'), 'plain', [['plain', t('Plain')], ['soft', t('Soft')], ['main', t('Main')], ['spark', t('Bright')]])
const ALT = text('alt', t('What it shows'), { hint: t('Read out to people who cannot see it.') })
const TITLE = text('title', t('Title'))
const LARGE = flag('large', t('Opens large with a click'))
const NEW_TAB = later({ ...flag('new_tab', t('Opens in a new tab')), when: leadsToPage })
const FIT = later(pick('fit', t('In its place'), 'fill', FITS))
const LINE_SIGN = later(sign())
const SIGN_BEHIND = later({ ...flag('icon_after', t('Behind the words')), when: (item) => Boolean(item.icon) })
const BUTTON_STYLE = pick('style', t('Looks'), 'full', [['full', t('Filled')], ['line', t('Outlined')], ['spark', t('Bright')]])
const BESIDE_IT = { ...list(t('Beside it'), [text('label', t('Words on it')), link(), BUTTON_STYLE, LINE_SIGN, SIGN_BEHIND, NEW_TAB], () => ({ label: t('More about it'), to: '', style: 'line' }), 2), enters: false }
const SITES = ['Facebook', 'Instagram', 'LinkedIn', 'Mastodon', 'Pinterest', 'TikTok', 'WhatsApp', 'X', 'YouTube', 'Bluesky', 'Discord', 'GitHub', 'Reddit', 'Snapchat', 'Telegram', 'Threads', 'Vimeo', 'Xing']
const SOCIAL_LOOKS = later(pick('looks', t('Shown as'), 'names', [['names', t('Names')], ['signs', t('Signs')], ['both', t('Both')]]))
const TITLED_TEXTS = [TITLE, { ...text('text', t('Words')), kind: 'long' }]

// A form is a list of questions, and of the steps they are asked in.
const isQuestion = (line) => !isStep(line)
const ANSWERED_WITH = pick('kind', t('Answered with'), 'line', [['line', t('A line')], ['long', t('Several lines')], ['name', t('A name')], ['email', t('An e-mail address')], ['phone', t('A phone number')], ['number', t('A number')], ['date', t('A day')], ['one', t('One of a few')], ['many', t('Some of a few')], ['yes', t('A tick')]], { listed: true, when: isQuestion })
const FORM_LINES = [
  text('title', t('Name of the step'), { when: isStep }),
  text('hint', t('A line under it'), { when: isStep, hint: t('Visitors see one step after the other. This page shows them all.') }),
  text('title', t('Question'), { when: isQuestion }),
  ANSWERED_WITH,
  { ...text('choices', t('What to choose from'), { hint: t('One in each line.') }), kind: 'long', when: (line) => line.kind === 'one' || line.kind === 'many' },
  text('hint', t('Small words below it'), { when: isQuestion }),
  { ...flag('needed', t('Must be answered')), when: isQuestion },
  { kind: 'rule', key: 'if_key', label: t('When it is asked'), when: (line, earlier) => isQuestion(line) && (earlier.some(isQuestion) || Boolean(line.if_key)) },
]
const freshQuestion = () => ({ title: t('Another question'), kind: 'line' })
const FORM_KINDS = [
  { label: t('A question'), hint: t('Something visitors answer.'), icon: 'question', fresh: freshQuestion, isFull: () => false },
  { label: t('A new step'), hint: t('What you add after it comes on the next page of the form.'), icon: 'section', fresh: () => ({ title: t('Next step'), kind: 'step' }), isFull: (lines) => lines.filter(isStep).length >= MOST_STEPS },
]

const inTwoWeeks = () => `${new Date(Date.now() + (14 * 86400000)).toISOString().slice(0, 10)} 18:00`

// ---- the pieces ----

const piece = (label, icon, span, rows, fresh, fields, more = {}) => ({ label, icon, span, rows, fresh, fields, ...more })
export const PIECES = {
  title: piece(t('Heading'), 'text', 8, 1, () => ({ text: words(t('A new heading')) }), [pick('size', t('Size'), 'mid', [['big', t('Large')], ['mid', t('Middle')], ['small', t('Small')]]), ALIGN, flag('typed', t('Is typed out letter by letter'))]),
  words: piece(t('Words'), 'words', 6, 2, () => ({ text: words(t('Write something here.')) }), [ALIGN]),
  button: piece(t('Button'), 'button', 3, 1, () => ({ label: t('Go on'), to: '/site' }), [text('label', t('Words on it')), link(), NEW_TAB, BUTTON_STYLE, later(pick('size', t('Size'), 'usual', SIZES)), ALIGN, later(sign()), SIGN_BEHIND, BESIDE_IT, rare(later(flag('wide', t('As wide as its place'))))]),
  picture: piece(t('Picture'), 'picture', 6, 6, () => ({ art: 'fields' }), [
    picture('art', t('Picture'), false),
    FIT,
    ALT,
    pick('shape', t('Shape'), 'rounded', [['rounded', t('Rounded')], ['plain', t('Square')], ['round', t('Round')], ['leaf', t('Leaf')], ['arch', t('Arch')], ['blob', t('Uneven')], ['hexagon', t('Six corners')], ['slant', t('Leaning')]], { when: (item) => item.fit !== 'whole' }), // corners would cut what is to be whole
    text('below', t('Words below it')),
    link(),
    NEW_TAB,
    { kind: 'figure', key: 'figure', label: t('Shape behind it'), figures: [['blob', t('Blob')], ['slab', t('Crooked')], ['offset', t('Shifted')], ['frame', t('Frame')], ['dots', t('Dots')]], rare: true },
    pick('figure_in', t('Colour of the shape'), 'second', TINTS, { rare: true, when: (item) => Boolean(item.figure) }),
    rare(LARGE),
    // One that is round, or has a shape behind it, keeps its own.
    rare(later(pick('phone_shape', t('Shape on a phone'), 'usual', [['usual', t('As usual (4 to 3)')], ['own', t('Its own')], ['wide', t('Wide')], ['square', t('Square')], ['tall', t('Tall')]], { listed: true, when: (item) => !item.figure && (item.fit === 'whole' || item.shape !== 'round') }))),
    pick('hover', t('When the pointer is on it'), '', [['', t('Nothing')], ['closer', t('Comes closer')], ['lift', t('Lifts')], ['tilt', t('Tilts')]], { listed: true, rare: true }),
    pick('filter', t('Colours'), '', [['', t('As they are')], ['grey', t('Black and white')], ['warm', t('Warm')], ['soft', t('Pale')], ['dark', t('Darker')]], { listed: true, rare: true }),
    pick('focus', t('What stays in view'), 'middle', [['middle', t('The middle')], ['top', t('The top')], ['bottom', t('The bottom')], ['left', t('The left')], ['right', t('The right')]], { listed: true, rare: true, hint: t('A picture fills its place. Where that has another shape, some of it is left out.') }),
    rare(flag('mirrored', t('Mirrored'))),
  ]),
  card: piece(t('Card'), 'card', 4, 6, () => ({ title: t('A card'), text: words(t('A few words about it.')), art: 'counter' }), [TITLE, link(), NEW_TAB, FILL, picture(), sign(), text('mark', t('Or a number or letter'), { hint: t('Shown where there is no sign.') })]),
  ticks: piece(t('Tick list'), 'tick', 5, 4, () => ({ list: [t('The first thing'), t('The second'), t('And one more')].map((title) => ({ title })) }), [list(t('What is on it'), [TITLE, LINE_SIGN], () => ({ title: t('One more') })), sign()]),
  number: piece(t('Number'), 'number', 3, 3, () => ({ value: 31, title: t('say what you count') }), [number('value', t('Number'), 999999999), text('before', t('Before it'), { placeholder: '€' }), text('after', t('After it'), { placeholder: '%' }), text('title', t('What it counts')), ALIGN]),
  bars: piece(t('Bars'), 'bars', 6, 4, () => ({ list: [[t('One'), 72], [t('Two'), 45], [t('Three'), 90]].map(([title, share]) => ({ title, share })) }), [list(t('Bars'), [TITLE, number('share', t('Of a hundred'), 100)], () => ({ title: t('One more'), share: 50 }))]),
  quote: piece(t('Quote'), 'quote', 6, 4, () => ({ text: words(t('Put a real customer’s words here, once they have agreed.')), who: t('Their name') }), [text('who', t('Who said it')), picture('art', t('Their picture'))]),
  price: piece(t('Price'), 'coin', 4, 8, () => ({ title: t('Medium'), price: '129 €', list: [{ title: t('What is in it') }, { title: t('And what else') }], label: t('Choose it') }), [TITLE, text('price', t('Price')), text('per', t('For what'), { placeholder: t('a month') }), list(t('What is in it'), [TITLE, LINE_SIGN], () => ({ title: t('One more') })), flag('best', t('The one we recommend')), text('label', t('Words on the button')), link()]),
  pairs: piece(t('Price list or hours'), 'pairs', 6, 5, () => ({ list: [[t('Tuesday to Friday'), '9 – 18'], [t('Saturday'), '9 – 14']].map(([title, value]) => ({ title, value })) }), [text('heading', t('Heading')), list(t('Lines'), [text('title', t('Left')), text('value', t('Right'))], () => ({ title: t('One more'), value: '' }))]),
  table: piece(t('Table'), 'board', 12, 6, () => ({ list: [['', t('Small'), t('Medium')], [t('The first thing'), '+', '+'], [t('The second'), '-', '+']].map((cells) => ({ cells })) }), [{ kind: 'table', key: 'list', label: t('Cells') }]),
  questions: piece(t('Questions'), 'question', 8, 5, () => ({ list: [{ title: t('Do I need an appointment?'), text: t('Write your answer here.') }] }), [list(t('Questions'), TITLED_TEXTS, () => ({ title: t('Another question?'), text: t('Its answer.') }))]),
  years: piece(t('Through the years'), 'clock', 8, 6, () => ({ list: [{ title: '1995', text: t('How it began') }, { title: '2008', text: t('What came next') }] }), [list(t('Years'), TITLED_TEXTS, () => ({ title: '2026', text: t('What happened') }))]),
  tabs: piece(t('Tabs'), 'tab', 8, 5, () => ({ list: [{ title: t('Delivery'), text: t('How it gets there.') }, { title: t('Returns'), text: t('How it comes back.') }] }), [list(t('Tabs'), TITLED_TEXTS, () => ({ title: t('Another'), text: t('Its words.') }), 12)]),
  slides: piece(t('Slides'), 'slides', 12, 9, () => ({ list: ['fields', 'table', 'bench'].map((art) => ({ art, title: t('A few words') })) }), [{ ...list(t('Slides'), [picture('art', t('Picture'), false), text('title', t('Words on it')), ALT, link()], () => ({ art: 'fields', title: '' })), many: true }, flag('moves', t('Moves on by itself'), t('Every six seconds, until somebody touches it.')), rare(FIT)]),
  wall: piece(t('Picture wall'), 'wall', 12, 8, () => ({ list: ['counter', 'table', 'garden', 'bench', 'desk', 'gathering'].map((art) => ({ art })), large: true }), [
    { ...list(t('Pictures'), [picture('art', t('Picture'), false), text('title', t('Words below it')), ALT, link()], () => ({ art: 'fields' })), many: true },
    later(pick('arrangement', t('Arranged'), 'even', [['even', t('Even')], ['first', t('First one large')], ['uneven', t('Uneven')], ['row', t('One row')]], { listed: true, hint: (item) => (item.arrangement === 'uneven' ? t('They follow each other from top to bottom.') : '') })),
    later(pick('beside', t('Beside each other'), 0, [[0, t('As many as fit')], ...[1, 2, 3, 4, 5, 6].map((count) => [count, String(count)])], { listed: true })),
    LARGE,
    rare(FIT),
    rare(later(pick('gap', t('Room between them'), 'usual', GAPS))),
    rare(later(pick('shape', t('Corners'), 'rounded', [['rounded', t('Rounded')], ['plain', t('Square')]]))),
  ]),
  compare: piece(t('Before and after'), 'compare', 8, 7, () => ({ art: 'bench', art2: 'counter' }), [picture('art', t('Before'), false), picture('art2', t('After'), false), ALT]),
  film: piece(t('Film'), 'film', 8, 7, () => ({ art: 'bench', title: t('What the film shows') }), [{ kind: 'film', key: 'film', label: t('Its address on YouTube or Vimeo') }, TITLE, picture('art', t('Picture in front of it'))]),
  map: piece(t('Map'), 'place', 7, 6, () => ({ place: t('Your street 1, Your town') }), [text('place', t('Address')), picture('art', t('Picture in front of it'))]),
  countdown: piece(t('Countdown'), 'clock', 6, 2, () => ({ until: inTwoWeeks(), over: t('It is over.') }), [{ kind: 'moment', key: 'until', label: t('Until') }, text('over', t('What it says afterwards'))]),
  line: piece(t('Line'), 'line', 12, 1, () => ({}), [pick('style', t('Looks'), 'thin', [['thin', t('Thin')], ['thick', t('Thick')], ['dots', t('Dots')], ['wave', t('Waves')]])]),
  social: piece(t('Social links'), 'link', 6, 1, () => ({ list: [{ site: 'Instagram', to: '' }, { site: 'YouTube', to: '' }], looks: 'signs' }), [
    list(t('Places'), [pick('site', t('Where'), 'Facebook', [...SITES.map((site) => [site, site]), ['Other', t('Somewhere else')]], { listed: true }), later(text('title', t('What it is called'), { when: (line) => line.site === 'Other' })), link(t('Not said yet'))], () => ({ site: 'Facebook', to: '' })),
    SOCIAL_LOOKS,
    ALIGN,
    later(flag('new_tab', t('Opens in a new tab'))),
  ]),
  share: piece(t('Share buttons'), 'on', 6, 1, () => ({ list: ['copy', 'email', 'WhatsApp'].map((way) => ({ way })), looks: 'signs' }), [list(t('Ways to share'), [pick('way', t('How'), 'copy', [['copy', t('Copy the link')], ['email', t('E-mail')], ...['WhatsApp', 'Facebook', 'LinkedIn', 'X'].map((way) => [way, way])], { listed: true })], () => ({ way: 'Facebook' }), 6), SOCIAL_LOOKS, ALIGN]),
  badge: piece(t('Badge'), 'tag', 3, 1, () => ({ title: t('New'), fill: 'spark' }), [TITLE, FILL, ALIGN]),
  running: piece(t('Running line'), 'on', 12, 1, () => ({ title: t('One piece of news   •   And another') }), [text('title', t('Words'))]),
  form: piece(t('Form'), 'form', 6, 9, () => ({ name: t('Contact'), label: t('Send'), thanks: t('Thank you. We will write to you soon.'), list: [{ title: t('Your name'), kind: 'name', needed: true }, { title: t('Your e-mail address'), kind: 'email', needed: true }, { title: t('How can we help?'), kind: 'long', needed: true }] }), [
    text('name', t('What you call it'), { hint: t('What is sent comes to Website, Messages, under this name.') }),
    { ...list(t('Questions'), FORM_LINES, freshQuestion), kinds: FORM_KINDS, noteOf: sentenceOf, follow: followRules },
    text('label', t('Words on the button')),
    { ...text('thanks', t('What it says afterwards')), kind: 'long' },
    link(t('Stay on the page')),
    later({ kind: 'people', key: 'tell', label: t('Who is told') }),
  ]),
  icon: piece(t('Sign'), 'star', 2, 2, () => ({ icon: 'star', align: 'middle' }), [
    sign(),
    later(pick('size', t('Size'), 'mid', [['small', t('Small')], ['mid', t('Middle')], ['big', t('Large')], ['huge', t('Very large')]])),
    later(pick('colour', t('Colour'), 'main', [['main', t('Main')], ['second', t('Second')], ['spark', t('Bright')], ['ink', t('As the words')]])),
    later(pick('ground', t('Behind it'), 'none', [['none', t('Nothing')], ['soft', t('Pale')], ['line', t('A line')], ['full', t('Filled')]])),
    later(pick('shape', t('Shape'), 'round', [['round', t('Round')], ['rounded', t('Rounded')], ['plain', t('Square')]], { when: (item) => Boolean(item.ground) && item.ground !== 'none' })),
    ALIGN,
    link(),
    NEW_TAB,
    later(text('alt', t('What it means'), { hint: t('Read out to people who cannot see it. Leave it empty if the words beside it say it.') })),
  ]),
  contents: piece(t('Table of contents'), 'words', 4, 4, () => ({ heading: t('On this page') }), [text('heading', t('Heading'))]),
}

let count = 0
export const newId = (letter) => `${letter}${Date.now().toString(36)}${(count += 1).toString(36)}`

// `kinds`: ours, or with those that other apps bring (parts.js).
export const newPiece = (type, col, row, kinds = PIECES) => ({ id: newId('i'), type, col, span: kinds[type].span, row, rows: kinds[type].rows, ...kinds[type].fresh() })
