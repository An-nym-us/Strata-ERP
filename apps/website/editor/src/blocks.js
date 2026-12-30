// The kinds of pieces a page is made of: what each is called, how large a new one is and what it holds, and what of it the
// panel asks for (PieceField.vue). What a piece may hold is the server's to say (Pieces.cpp).
import { t } from 'studio-kit'

export const words = (text) => [{ t: text }]

// ---- what is asked for ----

const text = (key, label, more = {}) => ({ kind: 'text', key, label, ...more })
const link = (none = t('Nowhere')) => ({ kind: 'link', key: 'to', label: t('Leads to'), none })
const flag = (key, label, hint = '') => ({ kind: 'flag', key, label, hint })
const picture = (key = 'art', label = t('Picture'), none = true) => ({ kind: 'picture', key, label, none })
const number = (key, label, most) => ({ kind: 'number', key, label, most })
// `usual`: what counts where nothing is said, the first choice the server knows.
const pick = (key, label, usual, choices, more = {}) => ({ kind: 'pick', key, label, usual, choices, ...more })
const list = (label, line, fresh, most = 40) => ({ kind: 'list', key: 'list', label, line, fresh, most })

const ALIGN = pick('align', t('Stands'), 'left', [['left', t('Left')], ['middle', t('In the middle')], ['right', t('Right')]])
const FILL = pick('fill', t('Colour'), 'plain', [['plain', t('Plain')], ['soft', t('Soft')], ['main', t('Main')], ['spark', t('Bright')]])
const ALT = text('alt', t('What it shows'), { hint: t('Read out to people who cannot see it.') })
const TITLE = text('title', t('Title'))
const LARGE = flag('large', t('Opens large with a click'))
const SITES = ['Facebook', 'Instagram', 'LinkedIn', 'Mastodon', 'Pinterest', 'TikTok', 'WhatsApp', 'X', 'YouTube']
const TITLED_TEXTS = [TITLE, { ...text('text', t('Words')), kind: 'long' }]

const inTwoWeeks = () => `${new Date(Date.now() + (14 * 86400000)).toISOString().slice(0, 10)} 18:00`

// ---- the pieces ----

const piece = (label, icon, span, rows, fresh, fields, more = {}) => ({ label, icon, span, rows, fresh, fields, ...more })
export const PIECES = {
  title: piece(t('Heading'), 'text', 8, 1, () => ({ text: words(t('A new heading')) }), [pick('size', t('Size'), 'mid', [['big', t('Large')], ['mid', t('Middle')], ['small', t('Small')]]), ALIGN, flag('typed', t('Is typed out letter by letter'))]),
  words: piece(t('Words'), 'words', 6, 2, () => ({ text: words(t('Write something here.')) }), [ALIGN]),
  button: piece(t('Button'), 'button', 3, 1, () => ({ label: t('Go on'), to: '/site' }), [text('label', t('Words on it')), link(), pick('style', t('Looks'), 'full', [['full', t('Filled')], ['line', t('Outlined')], ['spark', t('Bright')]]), ALIGN]),
  picture: piece(t('Picture'), 'picture', 6, 6, () => ({ art: 'bike' }), [
    picture('art', t('Picture'), false),
    ALT,
    pick('shape', t('Shape'), 'rounded', [['rounded', t('Rounded')], ['plain', t('Square')], ['round', t('Round')], ['leaf', t('Leaf')], ['arch', t('Arch')]]),
    pick('hover', t('When the pointer is on it'), '', [['', t('Nothing')], ['closer', t('Comes closer')], ['lift', t('Lifts')], ['tilt', t('Tilts')]], { listed: true }),
    text('below', t('Words below it')),
    link(),
    LARGE,
    pick('filter', t('Colours'), '', [['', t('As they are')], ['grey', t('Black and white')], ['warm', t('Warm')], ['soft', t('Pale')], ['dark', t('Darker')]], { listed: true }),
    pick('focus', t('What stays in view where it is cut'), 'middle', [['middle', t('The middle')], ['top', t('The top')], ['bottom', t('The bottom')], ['left', t('The left')], ['right', t('The right')]], { listed: true }),
    flag('mirrored', t('Mirrored')),
  ]),
  card: piece(t('Card'), 'card', 4, 6, () => ({ title: t('A card'), text: words(t('A few words about it.')), art: 'cargo' }), [TITLE, link(), FILL, picture(), { kind: 'icon', key: 'icon', label: t('Sign') }, text('mark', t('Or a number or letter'), { hint: t('Shown where there is no sign.') })]),
  ticks: piece(t('Tick list'), 'tick', 5, 4, () => ({ list: [t('The first thing'), t('The second'), t('And one more')].map((title) => ({ title })) }), [list(t('What is on it'), [TITLE], () => ({ title: t('One more') })), { kind: 'icon', key: 'icon', label: t('Sign') }]),
  number: piece(t('Number'), 'number', 3, 3, () => ({ value: 31, title: t('years on this street') }), [number('value', t('Number'), 999999999), text('before', t('Before it'), { placeholder: '€' }), text('after', t('After it'), { placeholder: '%' }), text('title', t('What it counts')), ALIGN]),
  bars: piece(t('Bars'), 'bars', 6, 4, () => ({ list: [[t('One'), 72], [t('Two'), 45], [t('Three'), 90]].map(([title, share]) => ({ title, share })) }), [list(t('Bars'), [TITLE, number('share', t('Of a hundred'), 100)], () => ({ title: t('One more'), share: 50 }))]),
  quote: piece(t('Quote'), 'quote', 6, 4, () => ({ text: words(t('Put a real customer’s words here, once they have agreed.')), who: t('Their name') }), [text('who', t('Who said it')), picture('art', t('Their picture'))]),
  price: piece(t('Price'), 'coin', 4, 8, () => ({ title: t('Full service'), price: '129 €', list: [{ title: t('What is in it') }, { title: t('And what else') }], label: t('Choose it') }), [TITLE, text('price', t('Price')), text('per', t('For what'), { placeholder: t('a month') }), list(t('What is in it'), [TITLE], () => ({ title: t('One more') })), flag('best', t('The one we recommend')), text('label', t('Words on the button')), link()]),
  pairs: piece(t('Price list or hours'), 'pairs', 6, 5, () => ({ list: [[t('Tuesday to Friday'), '9 – 18'], [t('Saturday'), '9 – 14']].map(([title, value]) => ({ title, value })) }), [text('heading', t('Heading')), list(t('Lines'), [text('title', t('Left')), text('value', t('Right'))], () => ({ title: t('One more'), value: '' }))]),
  table: piece(t('Table'), 'board', 12, 6, () => ({ list: [['', t('Check'), t('Full service')], [t('Brakes and gears'), '+', '+'], [t('New cables'), '-', '+']].map((cells) => ({ cells })) }), [{ kind: 'table', key: 'list', label: t('Cells') }]),
  questions: piece(t('Questions'), 'question', 8, 5, () => ({ list: [{ title: t('Do I need an appointment?'), text: t('For small things, no.') }] }), [list(t('Questions'), TITLED_TEXTS, () => ({ title: t('Another question?'), text: t('Its answer.') }))]),
  years: piece(t('Through the years'), 'clock', 8, 6, () => ({ list: [{ title: '1995', text: t('How it began') }, { title: '2008', text: t('What came next') }] }), [list(t('Years'), TITLED_TEXTS, () => ({ title: '2026', text: t('What happened') }))]),
  tabs: piece(t('Tabs'), 'tab', 8, 5, () => ({ list: [{ title: t('Delivery'), text: t('How it gets there.') }, { title: t('Returns'), text: t('How it comes back.') }] }), [list(t('Tabs'), TITLED_TEXTS, () => ({ title: t('Another'), text: t('Its words.') }), 12)]),
  slides: piece(t('Slides'), 'slides', 12, 9, () => ({ list: ['hills', 'street', 'workshop'].map((art) => ({ art, title: t('A few words') })) }), [list(t('Slides'), [picture('art', t('Picture'), false), text('title', t('Words on it')), ALT, link()], () => ({ art: 'hills', title: '' })), flag('moves', t('Moves on by itself'), t('Every six seconds, until somebody touches it.'))]),
  wall: piece(t('Picture wall'), 'wall', 12, 8, () => ({ list: ['street', 'bike', 'kids', 'workshop', 'cargo', 'parts'].map((art) => ({ art })), large: true }), [list(t('Pictures'), [picture('art', t('Picture'), false), text('title', t('Words below it')), ALT, link()], () => ({ art: 'bike' })), LARGE]),
  compare: piece(t('Before and after'), 'compare', 8, 7, () => ({ art: 'parts', art2: 'bike' }), [picture('art', t('Before'), false), picture('art2', t('After'), false), ALT]),
  film: piece(t('Film'), 'film', 8, 7, () => ({ art: 'workshop', title: t('A morning in the workshop') }), [{ kind: 'film', key: 'film', label: t('Its address on YouTube or Vimeo') }, TITLE, picture('art', t('Picture in front of it'))]),
  map: piece(t('Map'), 'place', 7, 6, () => ({ place: t('Your street 1, Your town') }), [text('place', t('Address')), picture('art', t('Picture in front of it'))]),
  countdown: piece(t('Countdown'), 'clock', 6, 2, () => ({ until: inTwoWeeks(), over: t('It is over.') }), [{ kind: 'moment', key: 'until', label: t('Until') }, text('over', t('What it says afterwards'))]),
  line: piece(t('Line'), 'line', 12, 1, () => ({}), [pick('style', t('Looks'), 'thin', [['thin', t('Thin')], ['thick', t('Thick')], ['dots', t('Dots')], ['wave', t('Waves')]])]),
  social: piece(t('Social links'), 'link', 6, 1, () => ({ list: [{ site: 'Instagram', to: '' }, { site: 'YouTube', to: '' }] }), [list(t('Places'), [pick('site', t('Where'), 'Facebook', SITES.map((site) => [site, site]), { listed: true }), link(t('Not said yet'))], () => ({ site: 'Facebook', to: '' })), ALIGN]),
  share: piece(t('Share buttons'), 'on', 6, 1, () => ({ list: ['copy', 'email', 'WhatsApp'].map((way) => ({ way })) }), [list(t('Ways to share'), [pick('way', t('How'), 'copy', [['copy', t('Copy the link')], ['email', t('E-mail')], ...['WhatsApp', 'Facebook', 'LinkedIn', 'X'].map((way) => [way, way])], { listed: true })], () => ({ way: 'Facebook' }), 6), ALIGN]),
  badge: piece(t('Badge'), 'tag', 3, 1, () => ({ title: t('New'), fill: 'spark' }), [TITLE, FILL, ALIGN]),
  running: piece(t('Running line'), 'on', 12, 1, () => ({ title: t('Winter check for 49 €   •   Open on Saturdays   •   We collect your bike') }), [text('title', t('Words'))]),
  form: piece(t('Form'), 'form', 6, 9, () => ({ name: t('Contact'), label: t('Send'), thanks: t('Thank you. We will write to you soon.'), list: [{ title: t('Your name'), kind: 'name', needed: true }, { title: t('Your e-mail address'), kind: 'email', needed: true }, { title: t('How can we help?'), kind: 'long', needed: true }] }), [
    text('name', t('What you call it'), { hint: t('What is sent comes to Website, Messages, under this name.') }),
    list(t('Questions'), [text('title', t('Question')), pick('kind', t('Answered with'), 'line', [['line', t('A line')], ['long', t('Several lines')], ['name', t('A name')], ['email', t('An e-mail address')], ['phone', t('A phone number')], ['number', t('A number')], ['date', t('A day')], ['one', t('One of a few')], ['many', t('Some of a few')], ['yes', t('A tick')]], { listed: true }), { ...text('choices', t('What to choose from'), { hint: t('One in each line.') }), kind: 'long', when: (line) => line.kind === 'one' || line.kind === 'many' }, text('hint', t('Small words below it')), flag('needed', t('Must be answered'))], () => ({ title: t('Another question'), kind: 'line' })),
    text('label', t('Words on the button')),
    { ...text('thanks', t('What it says afterwards')), kind: 'long' },
    link(t('Stay on the page')),
  ]),
  contents: piece(t('Table of contents'), 'words', 4, 4, () => ({ heading: t('On this page') }), [text('heading', t('Heading'))]),
}

let count = 0
export const newId = (letter) => `${letter}${Date.now().toString(36)}${(count += 1).toString(36)}`

export const newPiece = (type, col, row) => ({ id: newId('i'), type, col, span: PIECES[type].span, row, rows: PIECES[type].rows, ...PIECES[type].fresh() })
