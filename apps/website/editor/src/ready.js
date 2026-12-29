// Ready sections to begin with, in groups, and pages made of them.
import { t } from 'studio-kit'

import { newId, newPiece, words } from './blocks.js'

// Pieces by their place: column, row, columns wide, rows high.
const put = (type, col, row, span, rows, more) => ({ ...newPiece(type, col, row), span, rows, ...more })
const title = (col, row, span, rows, said, more = {}) => put('title', col, row, span, rows, { text: words(said), ...more })
const text = (col, row, span, rows, said, more = {}) => put('words', col, row, span, rows, { text: words(said), ...more })
const button = (col, row, span, label, style = 'full', more = {}) => put('button', col, row, span, 1, { label, style, ...more })
const picture = (col, row, span, rows, art, more = {}) => put('picture', col, row, span, rows, { art, ...more })
const card = (col, row, span, rows, name, said, more = {}) => put('card', col, row, span, rows, { title: name, text: words(said), art: '', ...more })
const quote = (col, row, span, rows) => put('quote', col, row, span, rows, {})
const lines = (type, col, row, span, rows, keys, list, more = {}) => put(type, col, row, span, rows, { list: list.map((line) => Object.fromEntries(keys.map((key, at) => [key, line[at]]))), ...more })
const cardsBeside = (row, rows, cards) => cards.map(([name, said, more], at) => card(1 + (at * (12 / cards.length)), row, 12 / cards.length, rows, name, said, more))
const MIDDLE = { align: 'middle' }

// [name, background, its pieces, what else the section says]
const GROUPS = [
  [t('Openers'), [
    [t('Big picture'), 'art:hills', () => [title(1, 3, 7, 3, t('Say what you do, large'), { size: 'big' }), text(1, 6, 6, 1, t('One sentence for the people you do it for.')), button(1, 7, 3, t('Go on')), button(4, 7, 3, t('Write to us'), 'line')], { room: 'large' }],
    [t('Words beside a picture'), 'ground', () => [title(1, 2, 6, 3, t('Your bike, looked after'), { size: 'big' }), text(1, 5, 5, 1, t('Say in a sentence what you do and for whom.')), button(1, 6, 3, t('Write to us')), picture(7, 1, 6, 8, 'workshop')]],
    [t('In the middle'), 'main', () => [title(3, 1, 8, 2, t('One clear sentence'), { size: 'big', ...MIDDLE }), text(4, 3, 6, 1, t('And one more that explains it.'), MIDDLE), button(5, 4, 4, t('Go on'), 'spark', MIDDLE)]],
    [t('Small strip'), 'soft', () => [title(1, 1, 8, 1, t('A page title')), text(1, 2, 8, 1, t('Where the reader is, in one line.'))], { room: 'small' }],
    [t('Slides'), 'ground', () => [lines('slides', 1, 1, 12, 9, ['art', 'title'], [['hills', t('Sunday rides')], ['street', t('Built for town')], ['workshop', t('Repairs in two days')]])], { room: 'small' }],
    [t('Running line'), 'spark', () => [put('running', 1, 1, 12, 1, {})], { room: 'small' }],
  ]],
  [t('Columns'), [
    [t('Three cards'), 'ground', () => cardsBeside(1, 7, [[t('City'), t('Light and quiet.'), { art: 'bike' }], [t('Cargo'), t('Children, crates, a sofa.'), { art: 'cargo' }], [t('Children'), t('Grows with them.'), { art: 'kids' }]])],
    [t('Three with signs'), 'soft', () => cardsBeside(1, 4, [[t('Honest'), t('You hear the price first.'), { icon: 'tick' }], [t('Quick'), t('Most repairs take two days.'), { icon: 'clock' }], [t('Near'), t('We collect within 10 km.'), { icon: 'place' }]])],
    [t('Four short ones'), 'ground', () => cardsBeside(1, 4, [[t('Brakes'), t('One line about it.'), { icon: 'wrench' }], [t('Gears'), t('One line about it.'), { icon: 'gear' }], [t('Paint'), t('One line about it.'), { icon: 'brush' }], [t('Lights'), t('One line about it.'), { icon: 'flash' }]])],
    [t('Uneven tiles'), 'ground', () => [card(1, 1, 7, 5, t('The large one'), t('For what matters most.'), { fill: 'main' }), card(8, 1, 5, 5, t('Beside it'), t('The second thing.'), { fill: 'spark' }), card(1, 6, 4, 5, t('Small'), t('The third thing.'), { fill: 'soft' }), picture(5, 6, 8, 5, 'street')]],
    [t('Two lists'), 'ground', () => [title(1, 1, 12, 1, t('What is included')), lines('ticks', 1, 2, 6, 3, ['title'], [[t('Brakes set')], [t('Gears set')], [t('Chain cleaned')]]), lines('ticks', 7, 2, 6, 3, ['title'], [[t('Tyres checked')], [t('Lights checked')], [t('Short test ride')]])]],
  ]],
  [t('Picture and words'), [
    [t('Picture left'), 'ground', () => [picture(1, 1, 6, 8, 'workshop'), title(8, 3, 5, 1, t('Behind the counter')), text(8, 4, 5, 3, t('Tell the story of the place, the people, or how a thing is made.'))]],
    [t('Picture right'), 'soft', () => [title(1, 3, 5, 1, t('Made in the back room')), text(1, 4, 5, 3, t('Every frame is measured, brazed and painted here.')), picture(7, 1, 6, 8, 'parts')]],
    [t('Before and after'), 'ground', () => [put('compare', 2, 1, 10, 8, {})]],
    [t('Film'), 'dark', () => [put('film', 2, 1, 10, 8, {})]],
  ]],
  [t('Galleries'), [
    [t('Picture wall'), 'ground', () => [put('wall', 1, 1, 12, 8, {})]],
    [t('Mosaic'), 'ground', () => [picture(1, 1, 6, 8, 'hills'), picture(7, 1, 6, 4, 'cargo'), picture(7, 5, 3, 4, 'kids'), picture(10, 5, 3, 4, 'parts')]],
    [t('Round pictures'), 'soft', () => [picture(2, 1, 3, 5, 'bike', { shape: 'round' }), picture(6, 1, 3, 5, 'kids', { shape: 'round' }), picture(10, 1, 3, 5, 'cargo', { shape: 'round' })]],
  ]],
  [t('Numbers'), [
    [t('Counting numbers'), 'main', () => [[31, t('years on this street')], [2, t('days for most repairs')], [640, t('bikes looked after a year')], [4, t('people')]].map(([value, said], at) => put('number', 1 + (at * 3), 1, 3, 3, { value, title: said }))],
    [t('Progress'), 'ground', () => [title(1, 1, 5, 2, t('This winter')), lines('bars', 6, 1, 7, 4, ['title', 'share'], [[t('Repairs done'), 72], [t('Bikes rebuilt'), 45], [t('For the school'), 90]])]],
    [t('Countdown'), 'spark', () => [title(1, 1, 6, 1, t('The winter sale ends in')), put('countdown', 7, 1, 6, 2, {})]],
  ]],
  [t('People'), [
    [t('The team'), 'ground', () => [title(1, 1, 12, 1, t('Who you will meet'), MIDDLE), ...cardsBeside(2, 4, [[t('A name'), t('What they do'), { icon: 'person' }], [t('A name'), t('What they do'), { icon: 'person' }], [t('A name'), t('What they do'), { icon: 'person' }]])]],
    [t('What a customer said'), 'soft', () => [quote(3, 1, 8, 4)]],
    [t('Three quotes'), 'ground', () => [quote(1, 1, 4, 5), quote(5, 1, 4, 5), quote(9, 1, 4, 5)]],
  ]],
  [t('Prices'), [
    [t('Three prices'), 'ground', () => [[t('Check'), '49 €', [t('Brakes and gears'), t('Chain cleaned')]], [t('Full service'), '129 €', [t('All of the check'), t('Wheels trued'), t('New cables')]], [t('Rebuild'), '290 €', [t('Taken apart'), t('Every bearing'), t('Painted if you like')]]].map(([name, price, list], at) => lines('price', 1 + (at * 4), 1, 4, 8, ['title'], list.map((one) => [one]), { title: name, price, best: at === 1 }))],
    [t('Price list'), 'soft', () => [title(1, 1, 4, 2, t('Small jobs')), lines('pairs', 5, 1, 8, 5, ['title', 'value'], [[t('New tube, fitted'), '18 €'], [t('Brake pads'), '24 €'], [t('Chain'), '39 €'], [t('Wheel trued'), '22 €']])]],
    [t('Side by side'), 'ground', () => [lines('table', 1, 1, 12, 6, ['cells'], [[['', t('Check'), t('Full service'), t('Rebuild')]], [[t('Brakes and gears'), '+', '+', '+']], [[t('New cables'), '-', '+', '+']], [[t('Bearings'), '-', '-', '+']]])]],
  ]],
  [t('Questions and steps'), [
    [t('Questions'), 'ground', () => [title(1, 1, 4, 2, t('Good to know')), lines('questions', 5, 1, 8, 5, ['title', 'text'], [[t('Do I need an appointment?'), t('For small things, no. For a full service, book a day.')], [t('Do you collect?'), t('Yes, within 10 km, for 15 €.')], [t('Do you take old bikes?'), t('If the frame is sound, yes.')]])]],
    [t('Steps'), 'soft', () => cardsBeside(1, 4, [[t('Bring it in'), t('Or have it collected.'), { mark: '1' }], [t('We look and call'), t('You hear the price first.'), { mark: '2' }], [t('Ride home'), t('Usually two days later.'), { mark: '3' }]])],
    [t('Through the years'), 'ground', () => [lines('years', 2, 1, 10, 6, ['title', 'text'], [['1995', t('A shed and two stands')], ['2008', t('The mill, and our first own frame')], ['2026', t('Four people, one coffee machine')]])]],
    [t('Tabs'), 'ground', () => [lines('tabs', 1, 1, 12, 4, ['title', 'text'], [[t('Delivery'), t('Ready bikes come within a week.')], [t('Returns'), t('Two weeks to change your mind.')], [t('Warranty'), t('Ten years on every frame.')]])]],
  ]],
  [t('Contact'), [
    [t('Map and hours'), 'ground', () => [put('map', 1, 1, 7, 7, {}), lines('pairs', 8, 1, 5, 6, ['title', 'value'], [[t('Monday'), t('closed')], [t('Tuesday to Friday'), '9 – 18'], [t('Saturday'), '9 – 14'], [t('Sunday'), t('closed')]], { heading: t('Open') })]],
    [t('Write to us'), 'soft', () => [title(1, 1, 5, 1, t('Write to us')), text(1, 2, 5, 2, t('We answer within a day.')), put('form', 7, 1, 6, 9, {})]],
    [t('Call to action'), 'spark', () => [title(1, 1, 8, 1, t('Not sure which one fits?')), button(10, 1, 3, t('Come and try'))], { room: 'small' }],
  ]],
  [t('Windows over the page'), [
    [t('An offer after a while'), 'main', () => [title(1, 1, 8, 1, t('First check for free')), text(1, 2, 8, 2, t('Say this word at the counter: spokes.')), button(1, 4, 5, t('Book a day'), 'spark')], { window: 'wait', wait: 8, pattern: 'dots' }],
    [t('More behind a link'), 'ground', () => [title(1, 1, 10, 1, t('What a full service is')), text(1, 2, 11, 3, t('We take the bike apart, clean every bearing, and put it together again.'))], { window: 'link' }],
    [t('How old are you?'), 'dark', () => [title(1, 1, 12, 1, t('Are you old enough?'), { align: 'middle' }), text(1, 2, 12, 2, t('What we show here is for adults.'), { align: 'middle' })], { window: 'age' }],
  ]],
  [t('Footers'), [
    [t('Name and hours'), 'dark', () => [text(1, 1, 6, 2, t('Your name\nYour street 1, Your town')), text(7, 1, 6, 2, t('Tuesday to Friday, 9 to 18\nSaturday, 9 to 14'), { align: 'right' })], { room: 'small' }],
    [t('Three columns'), 'dark', () => [title(1, 1, 4, 1, t('Visit us'), { size: 'small' }), text(1, 2, 4, 2, t('Your street 1\nYour town')), title(5, 1, 4, 1, t('Write or call'), { size: 'small' }), text(5, 2, 4, 2, t('hello@example.com\n+1 555 0100')), title(9, 1, 4, 1, t('Follow us'), { size: 'small' }), put('social', 9, 2, 4, 2, {})], { room: 'small' }],
  ]],
  [t('Blank'), [[t('Empty section'), 'ground', () => []]]],
]
export const READY_GROUPS = GROUPS.map(([label, sections]) => ({ label, sections: sections.map(([name, background, items, more]) => ({ label: name, background, make: () => ({ id: newId('s'), name, background, items: items(), ...more }) })) }))

const sectionNamed = (name) => READY_GROUPS.flatMap((group) => group.sections).find((section) => section.label === name).make()
// What a new page can begin with: its name, and its sections.
export const TEMPLATES = [
  [t('Empty'), []],
  [t('Landing page'), [t('Words beside a picture'), t('Three with signs'), t('What a customer said'), t('Call to action')]],
  [t('Services'), [t('Small strip'), t('Steps'), t('Three prices'), t('Questions')]],
  [t('About us'), [t('Small strip'), t('Picture left'), t('Through the years'), t('The team')]],
  [t('Contact'), [t('Small strip'), t('Write to us'), t('Map and hours')]],
  [t('Questions'), [t('Small strip'), t('Questions'), t('Call to action')]],
].map(([label, names]) => ({ label, make: () => ({ sections: names.map(sectionNamed) }) }))
