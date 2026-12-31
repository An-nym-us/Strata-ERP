// Ready sections to begin with, in groups, and pages made of them.
import { t } from 'studio-kit'

import { blank } from './blanks.js'
import { newId } from './blocks.js'
import { legalPages } from './legal-pages.js'
import { button, card, cardsBeside, lines, picture, put, quote, text, title } from './section-parts.js'

const step = (name, hint = '') => ({ title: name, kind: 'step', hint })
const requestLines = () => [
  step(t('What you need')),
  { title: t('What is it about?'), kind: 'one', choices: t('Something new\nSomething to repair\nA question'), needed: true },
  step(t('A little more about it'), t('A few words are enough.')),
  { title: t('Tell us about it.'), kind: 'long', needed: true },
  { title: t('When do you need it?'), kind: 'date' },
  step(t('How we reach you')),
  { title: t('Your name'), kind: 'name', needed: true },
  { title: t('Your e-mail address'), kind: 'email', needed: true },
]
const bookingLines = () => [
  { title: t('Which day suits you?'), kind: 'date', needed: true },
  { title: t('Shall we come to you?'), kind: 'yes', key: 'collect' },
  { title: t('Where to?'), kind: 'line', needed: true, hint: t('Street and number'), if_key: 'collect', if_how: 'is', if_what: 'yes' },
  { title: t('Your name'), kind: 'name', needed: true },
  { title: t('Your phone number'), kind: 'phone', needed: true },
]
const MIDDLE = { align: 'middle' }

// Each group and each section has a key, which stays whatever language its name is said in:
// [key, name, background, its pieces, what else the section says]
const GROUPS = [
  ['openers', t('Openers'), [
    ['big-picture', t('Big picture'), 'art:fields', () => [title(1, 3, 7, 3, t('Say what you do, large'), { size: 'big' }), text(1, 6, 6, 1, t('One sentence for the people you do it for.')), button(1, 7, 3, t('Go on')), button(4, 7, 3, t('Write to us'), 'line')], { room: 'large' }],
    ['words-beside-a-picture', t('Words beside a picture'), 'ground', () => [title(1, 2, 6, 3, t('Say what you do for people'), { size: 'big' }), text(1, 5, 5, 1, blank(t('Say in a sentence what you do and for whom'))), button(1, 6, 3, t('Write to us')), picture(7, 1, 6, 8, 'counter')]],
    ['in-the-middle', t('In the middle'), 'main', () => [title(3, 1, 8, 2, t('One clear sentence'), { size: 'big', ...MIDDLE }), text(4, 3, 6, 1, t('And one more that explains it.'), MIDDLE), button(5, 4, 4, t('Go on'), 'spark', MIDDLE)], { mix: 'second', mix_way: 'middle', figure: 'blobs' }],
    ['small-strip', t('Small strip'), 'soft', () => [title(1, 1, 8, 1, t('A page title')), text(1, 2, 8, 1, t('Where the reader is, in one line.'))], { room: 'small' }],
    ['slides', t('Slides'), 'ground', () => [lines('slides', 1, 1, 12, 9, ['art', 'title'], [['fields', t('Your first picture')], ['table', t('Your second')], ['bench', t('And one more')]])], { room: 'small' }],
    ['running-line', t('Running line'), 'spark', () => [put('running', 1, 1, 12, 1, {})], { room: 'small' }],
  ]],
  ['colour', t('Colour and movement'), [
    ['a-picture-that-moves-slower', t('A picture that moves slower'), 'art:counter', () => [title(1, 3, 7, 3, t('The doors are open'), { size: 'big' }), text(1, 6, 6, 1, t('Say what somebody sees who comes in.')), button(1, 7, 3, t('Come and see'))], { room: 'large', drift: 'much', appear: 'rise' }],
    ['a-picture-that-stays', t('A picture that stays'), 'art:bench', () => [title(1, 2, 7, 1, t('What you never do halfway')), text(1, 3, 6, 2, t('One or two sentences about how you work.'))], { room: 'large', drift: 'still' }],
    ['colour-from-the-corner', t('Colour from the corner'), 'main', () => [title(1, 1, 7, 2, t('Something new this season'), { size: 'big' }), text(1, 3, 6, 1, t('Say what it is, and for whom.')), button(1, 4, 3, t('Show me'), 'spark')], { mix: 'second', mix_way: 'corner', figure: 'rings', figure_in: 'spark', appear: 'side' }],
    ['one-after-the-other', t('One after the other'), 'soft', () => cardsBeside(1, 4, [[t('Choose'), t('What suits you.'), { mark: '1', fill: 'main' }], [t('Tell us'), t('What it should be like.'), { mark: '2', fill: 'spark' }], [t('Have it'), t('In about {0}.', blank(t('how long'))), { mark: '3' }]]), { mix: 'ground', appear: 'rise', in_turn: true }],
    ['picture-before-dots', t('Picture before dots'), 'ground', () => [picture(1, 1, 6, 8, 'counter', { figure: 'dots', figure_in: 'spark', appear: 'side' }), title(8, 3, 5, 1, t('The thing people ask for'), { appear: 'far' }), text(8, 4, 5, 3, t('Say what it does, and why they come back for it.'), { appear: 'far', appear_after: 3 })]],
    ['numbers-on-steps', t('Numbers on steps'), 'dark', () => [[3, t('places')], [18, t('minutes on foot')], [212, t('members')]].map(([value, said], at) => put('number', 1 + (at * 4), 1, 4, 3, { value, title: said })), { figure: 'steps', figure_in: 'main', appear: 'grow', in_turn: true }],
  ]],
  ['columns', t('Columns'), [
    ['three-cards', t('Three cards'), 'ground', () => cardsBeside(1, 7, [[t('The first'), t('One line about it.'), { art: 'counter' }], [t('The second'), t('One line about it.'), { art: 'table' }], [t('The third'), t('One line about it.'), { art: 'garden' }]])],
    ['three-with-signs', t('Three with signs'), 'soft', () => cardsBeside(1, 4, [[t('Honest'), t('One line about it.'), { icon: 'tick' }], [t('Quick'), t('One line about it.'), { icon: 'clock' }], [t('Near'), t('One line about it.'), { icon: 'place' }]]), { appear: 'rise', in_turn: true }],
    ['four-short-ones', t('Four short ones'), 'ground', () => cardsBeside(1, 4, [[t('Advice'), t('One line about it.'), { icon: 'speech' }], [t('Service'), t('One line about it.'), { icon: 'gear' }], [t('Delivery'), t('One line about it.'), { icon: 'box' }], [t('Care'), t('One line about it.'), { icon: 'heart' }]])],
    ['uneven-tiles', t('Uneven tiles'), 'ground', () => [card(1, 1, 7, 5, t('The large one'), t('For what matters most.'), { fill: 'main' }), card(8, 1, 5, 5, t('Beside it'), t('The second thing.'), { fill: 'spark' }), card(1, 6, 4, 5, t('Small'), t('The third thing.'), { fill: 'soft' }), picture(5, 6, 8, 5, 'gathering')]],
    ['two-lists', t('Two lists'), 'ground', () => [title(1, 1, 12, 1, t('What is included')), lines('ticks', 1, 2, 6, 3, ['title'], [[t('The first thing')], [t('The second thing')], [t('The third thing')]]), lines('ticks', 7, 2, 6, 3, ['title'], [[t('The fourth thing')], [t('The fifth thing')], [t('The sixth thing')]])]],
  ]],
  ['picture-words', t('Picture and words'), [
    ['picture-left', t('Picture left'), 'ground', () => [picture(1, 1, 6, 8, 'counter'), title(8, 3, 5, 1, t('Behind the counter')), text(8, 4, 5, 3, t('Tell the story of the place, the people, or how a thing is made.'))]],
    ['picture-right', t('Picture right'), 'soft', () => [title(1, 3, 5, 1, t('Made in the back room')), text(1, 4, 5, 3, t('Say how it is made, and by whom.')), picture(7, 1, 6, 8, 'bench', { figure: 'offset' })]],
    ['before-and-after', t('Before and after'), 'ground', () => [put('compare', 2, 1, 10, 8, {})]],
    ['film', t('Film'), 'dark', () => [put('film', 2, 1, 10, 8, {})]],
  ]],
  ['galleries', t('Galleries'), [
    ['picture-wall', t('Picture wall'), 'ground', () => [put('wall', 1, 1, 12, 8, {})]],
    ['mosaic', t('Mosaic'), 'ground', () => [picture(1, 1, 6, 8, 'fields'), picture(7, 1, 6, 4, 'gathering'), picture(7, 5, 3, 4, 'garden'), picture(10, 5, 3, 4, 'desk')]],
    ['round-pictures', t('Round pictures'), 'soft', () => [picture(2, 1, 3, 5, 'counter', { shape: 'round' }), picture(6, 1, 3, 5, 'table', { shape: 'round' }), picture(10, 1, 3, 5, 'garden', { shape: 'round' })]],
  ]],
  ['numbers', t('Numbers'), [
    ['counting-numbers', t('Counting numbers'), 'main', () => [[12, t('years')], [2, t('days')], [640, t('a year')], [4, t('people')]].map(([value, said], at) => put('number', 1 + (at * 3), 1, 3, 3, { value, title: said }))],
    ['progress', t('Progress'), 'ground', () => [title(1, 1, 5, 2, t('This winter')), lines('bars', 6, 1, 7, 4, ['title', 'share'], [[t('The first goal'), 72], [t('The second'), 45], [t('The third'), 90]])]],
    ['countdown', t('Countdown'), 'spark', () => [title(1, 1, 6, 1, t('The winter sale ends in')), put('countdown', 7, 1, 6, 2, {})]],
  ]],
  ['people', t('People'), [
    ['the-team', t('The team'), 'ground', () => [title(1, 1, 12, 1, t('Who you will meet'), MIDDLE), ...cardsBeside(2, 4, [[t('A name'), t('What they do'), { icon: 'person' }], [t('A name'), t('What they do'), { icon: 'person' }], [t('A name'), t('What they do'), { icon: 'person' }]])]],
    ['what-a-customer-said', t('What a customer said'), 'soft', () => [quote(3, 1, 8, 4)]],
    ['three-quotes', t('Three quotes'), 'ground', () => [quote(1, 1, 4, 5), quote(5, 1, 4, 5), quote(9, 1, 4, 5)]],
  ]],
  ['prices', t('Prices'), [
    ['three-prices', t('Three prices'), 'ground', () => [[t('Small'), '49 €', [t('The first thing'), t('The second')]], [t('Medium'), '129 €', [t('The first thing'), t('The second'), t('The third')]], [t('Large'), '290 €', [t('The first thing'), t('The second'), t('The third')]]].map(([name, price, list], at) => lines('price', 1 + (at * 4), 1, 4, 8, ['title'], list.map((one) => [one]), { title: name, price, best: at === 1 }))],
    ['price-list', t('Price list'), 'soft', () => [title(1, 1, 4, 2, t('Small jobs')), lines('pairs', 5, 1, 8, 5, ['title', 'value'], [[t('One thing'), '18 €'], [t('Two things'), '24 €'], [t('Three things'), '39 €'], [t('Four things'), '22 €']])]],
    ['side-by-side', t('Side by side'), 'ground', () => [lines('table', 1, 1, 12, 6, ['cells'], [[['', t('Small'), t('Medium'), t('Large')]], [[t('The first thing'), '+', '+', '+']], [[t('The second'), '-', '+', '+']], [[t('The third'), '-', '-', '+']]])]],
  ]],
  ['questions', t('Questions and steps'), [
    ['questions', t('Questions'), 'ground', () => [title(1, 1, 4, 2, t('Good to know')), lines('questions', 5, 1, 8, 5, ['title', 'text'], [[t('Do I need an appointment?'), t('Write your answer here.')], [t('How can I pay?'), t('Write your answer here.')], [t('Where can I park?'), t('Write your answer here.')]])]],
    ['steps', t('Steps'), 'soft', () => cardsBeside(1, 4, [[t('Tell us'), t('One line about it.'), { mark: '1' }], [t('We look at it'), t('One line about it.'), { mark: '2' }], [t('It is done'), t('One line about it.'), { mark: '3' }]])],
    ['through-the-years', t('Through the years'), 'ground', () => [lines('years', 2, 1, 10, 6, ['title', 'text'], [['1995', t('How it began')], ['2008', t('What came next')], ['2026', t('Where we are today')]])]],
    ['tabs', t('Tabs'), 'ground', () => [lines('tabs', 1, 1, 12, 4, ['title', 'text'], [[t('Delivery'), t('Say how long it takes, and what it costs.')], [t('Returns'), t('Say how somebody gives something back.')], [t('Warranty'), t('Say how long, and for what.')]])]],
  ]],
  ['contact', t('Contact'), [
    ['map-and-hours', t('Map and hours'), 'ground', () => [put('map', 1, 1, 7, 7, {}), lines('pairs', 8, 1, 5, 6, ['title', 'value'], [[t('Monday'), t('closed')], [t('Tuesday to Friday'), '9 – 18'], [t('Saturday'), '9 – 14'], [t('Sunday'), t('closed')]], { heading: t('Open') })]],
    ['write-to-us', t('Write to us'), 'soft', () => [title(1, 1, 5, 1, t('Write to us')), text(1, 2, 5, 2, t('We answer within a day.')), put('form', 7, 1, 6, 9, {})]],
    ['request-in-three-steps', t('Request in three steps'), 'ground', () => [title(1, 1, 5, 1, t('Tell us what you need')), text(1, 2, 5, 2, t('Three short steps, two minutes.')), put('form', 7, 1, 6, 10, { name: t('Request'), list: requestLines() })]],
    ['booking-with-a-question-after-an-answer', t('Booking with a question after an answer'), 'soft', () => [title(1, 1, 5, 1, t('Book a day')), text(1, 2, 5, 2, t('We only ask what we need to know.')), put('form', 7, 1, 6, 10, { name: t('Booking'), list: bookingLines() })]],
    ['call-to-action', t('Call to action'), 'spark', () => [title(1, 1, 8, 1, t('Not sure which one fits?')), button(10, 1, 3, t('Come and try'))], { room: 'small' }],
  ]],
  ['windows', t('Windows over the page'), [
    ['an-offer-after-a-while', t('An offer after a while'), 'main', () => [title(1, 1, 8, 1, t('Something for new visitors')), text(1, 2, 8, 2, t('Say what it is, and until when.')), button(1, 4, 5, t('Book a day'), 'spark')], { window: 'wait', wait: 8, pattern: 'dots' }],
    ['more-behind-a-link', t('More behind a link'), 'ground', () => [title(1, 1, 10, 1, t('More about it')), text(1, 2, 11, 3, t('Everything that would be too long for the page.'))], { window: 'link' }],
    ['how-old-are-you', t('How old are you?'), 'dark', () => [title(1, 1, 12, 1, t('Are you old enough?'), { align: 'middle' }), text(1, 2, 12, 2, t('What we show here is for adults.'), { align: 'middle' })], { window: 'age' }],
  ]],
  ['footers', t('Footers'), [
    ['name-and-hours', t('Name and hours'), 'dark', () => [text(1, 1, 6, 2, t('Your name\nYour street 1, Your town')), text(7, 1, 6, 2, t('Tuesday to Friday, 9 to 18\nSaturday, 9 to 14'), { align: 'right' })], { room: 'small' }],
    ['three-columns', t('Three columns'), 'dark', () => [title(1, 1, 4, 1, t('Visit us'), { size: 'small' }), text(1, 2, 4, 2, t('Your street 1\nYour town')), title(5, 1, 4, 1, t('Write or call'), { size: 'small' }), text(5, 2, 4, 2, t('hello@example.com\n+1 555 0100')), title(9, 1, 4, 1, t('Follow us'), { size: 'small' }), put('social', 9, 2, 4, 2, {})], { room: 'small' }],
  ]],
  ['blank', t('Blank'), [['empty-section', t('Empty section'), 'ground', () => []]]],
]
export const READY_GROUPS = GROUPS.map(([key, label, sections]) => ({ key, label, sections: sections.map(([name, words, background, items, more]) => ({ key: name, label: words, background, make: () => ({ id: newId('s'), name: words, background, items: items(), ...more }) })) }))

// A new section made of the ready one with this key.
export const sectionNamed = (key) => READY_GROUPS.flatMap((group) => group.sections).find((section) => section.key === key).make()
// What a new page can begin with: its key, its name, and its sections.
export const TEMPLATES = [
  ['empty', t('Empty'), []],
  ['landing', t('Landing page'), ['words-beside-a-picture', 'three-with-signs', 'what-a-customer-said', 'call-to-action']],
  ['services', t('Services'), ['small-strip', 'steps', 'three-prices', 'questions']],
  ['about', t('About us'), ['small-strip', 'picture-left', 'through-the-years', 'the-team']],
  ['contact', t('Contact'), ['small-strip', 'write-to-us', 'map-and-hours']],
  ['questions', t('Questions'), ['small-strip', 'questions', 'call-to-action']],
].map(([key, label, names]) => ({ key, label, make: () => ({ sections: names.map(sectionNamed) }) })).concat(legalPages())
