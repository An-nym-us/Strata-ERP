// The words each thing of the website editor is found by, beside its own name: what other programs call it, and what people say. And
// what the signs and our own drawings are called.
// To translate: write what people would type in your language, as many words as you like, with commas. It need not say the same.
import { finds, plainly, t } from 'studio-kit'

// The pieces, by their kind.
export const pieceWords = () => ({
  title: t('headline, header, title, h1, text'),
  words: t('text, paragraph, body, copy, writing'),
  button: t('link, call to action, cta, click, icon, symbol'),
  picture: t('image, photo, logo, img'),
  card: t('box, tile, teaser, feature, column, icon, symbol'),
  ticks: t('list, checklist, bullets, bullet points, advantages, icon, symbol'),
  number: t('counter, count up, statistic, figure, facts'),
  bars: t('progress, skills, chart, percent, graph'),
  quote: t('testimonial, review, customer, opinion, reference'),
  price: t('pricing, plan, package, offer, subscription'),
  pairs: t('opening hours, menu card, list, table, dishes, business hours'),
  table: t('grid, comparison, spreadsheet, rows, columns'),
  questions: t('faq, accordion, collapse, toggle, help, answers'),
  years: t('timeline, history, milestones, story'),
  tabs: t('tabs, register, switch, sections'),
  slides: t('slider, carousel, slideshow, gallery, banner'),
  wall: t('gallery, photos, images, album, portfolio, masonry, grid'),
  compare: t('before after, slider, comparison, renovation'),
  film: t('video, movie, youtube, vimeo, clip, embed'),
  map: t('location, address, google maps, directions, where'),
  countdown: t('timer, deadline, clock, launch, sale ends'),
  line: t('divider, separator, rule, hr, spacer'),
  social: t('social media, facebook, instagram, follow, icons, links'),
  share: t('share, recommend, whatsapp, social media, send'),
  badge: t('label, tag, ribbon, new, sticker, sale'),
  running: t('marquee, ticker, news, scrolling text'),
  form: t('contact form, booking, enquiry, email, registration, survey, input'),
  contents: t('table of contents, jump links, anchor, navigation'),
  icon: t('icon, symbol, pictogram, emblem'),
})

// The ready sections, by their keys in ready.js, and the groups of them. A section is found by the words of its group as well.
export const sectionWords = () => ({
  'group:openers': t('hero, banner, header, top, intro, start, cover'),
  'group:colour': t('parallax, animation, effect, background, scroll'),
  'group:columns': t('features, services, benefits, boxes, grid, tiles'),
  'group:picture-words': t('about, text and image, media, story'),
  'group:galleries': t('gallery, photos, images, portfolio, album'),
  'group:numbers': t('statistics, counter, facts, progress'),
  'group:people': t('team, staff, testimonials, reviews, customers, references'),
  'group:prices': t('pricing, plans, packages, menu card, tariff'),
  'group:questions': t('faq, accordion, process, timeline, history, help'),
  'group:contact': t('contact, form, map, location, booking, call to action, cta'),
  'group:windows': t('popup, pop-up, modal, dialog, overlay, newsletter, age check, offer'),
  'group:footers': t('footer, bottom, imprint, social media'),
  'group:blank': t('empty, blank, own, custom'),
  'small-strip': t('page title, breadcrumb, subheader'),
  slides: t('slider, carousel, slideshow'),
  'running-line': t('marquee, ticker'),
  'before-and-after': t('comparison'),
  film: t('video, youtube'),
  countdown: t('timer, deadline'),
  'what-a-customer-said': t('testimonial, review'),
  'three-quotes': t('testimonial, review'),
  'write-to-us': t('contact form, email'),
  'request-in-three-steps': t('booking, appointment, request'),
  'booking-with-a-question-after-an-answer': t('booking, appointment, request'),
  'how-old-are-you': t('age check, adults, alcohol'),
})

// The signs. The first word is what one is called, and so it is with our drawings below.
export const signWords = () => ({
  // Everyday
  tick: t('Tick, check, done, yes'),
  star: t('Star, favourite, favorite, rating'),
  heart: t('Heart, love, like'),
  question: t('Question, help, support'),
  cross: t('Cross, no, wrong, close'),
  plus: t('Plus, add, more'),
  minus: t('Minus, less'),
  info: t('Information, about'),
  warning: t('Warning, careful, danger'),
  bell: t('Bell, news, reminder'),
  pin: t('Pin, note'),
  flag: t('Flag, goal, country'),
  bookmark: t('Bookmark, save, remember'),
  search: t('Magnifying glass, search, find'),
  eye: t('Eye, see, look, view'),
  arrow: t('Arrow, on, next, forward'),
  link: t('Link, chain, connect'),
  quote: t('Quotation marks, said, opinion'),
  smile: t('Smile, happy, friendly'),
  thumb: t('Thumbs up, good, like, recommend'),
  // People and talking
  person: t('Person, user, customer'),
  people: t('People, team, group'),
  hands: t('Handshake, partner, help'),
  speech: t('Speech bubble, chat, comment, message'),
  phone: t('Telephone, call, contact'),
  mail: t('Envelope, mail, email, letter'),
  child: t('Child, kid, family'),
  baby: t('Baby, birth, pram'),
  headset: t('Headset, support, call centre'),
  letter: t('Open letter, newsletter, post'),
  megaphone: t('Megaphone, offer, announcement'),
  medal: t('Medal, award, quality'),
  crown: t('Crown, best, premium'),
  // Places and time
  place: t('Place, pin, map, location, address'),
  house: t('House, home, start'),
  globe: t('Globe, world, language, website'),
  clock: t('Clock, time, hours'),
  calendar: t('Calendar, date, appointment'),
  map: t('Map, plan, route'),
  compass: t('Compass, direction, adventure'),
  signpost: t('Signpost, way, choice'),
  door: t('Door, entrance, open'),
  shop: t('Shop, store, market'),
  factory: t('Factory, industry, production'),
  office: t('Office, building, company'),
  school: t('School, graduate, course'),
  church: t('Church, wedding, religion'),
  bridge: t('Bridge, connection, building'),
  hourglass: t('Hourglass, waiting, patience'),
  stopwatch: t('Stopwatch, fast, time'),
  castle: t('Castle, sight, history'),
  // Trade and tools
  wrench: t('Wrench, spanner, repair, tool, service'),
  gear: t('Gear, cog, settings, technology'),
  brush: t('Brush, paint, design, colour, color'),
  flash: t('Lightning, power, energy, fast'),
  flame: t('Flame, fire, hot, heating'),
  key: t('Key, access, rent'),
  lock: t('Lock, secure, private'),
  shield: t('Shield, safe, protection, insurance'),
  hammer: t('Hammer, build, craft'),
  screwdriver: t('Screwdriver, fitting, assembly'),
  saw: t('Saw, wood, joiner'),
  ruler: t('Ruler, measure, size'),
  pencil: t('Pencil, write, draw, edit'),
  roller: t('Paint roller, paint, wall'),
  bucket: t('Bucket, cleaning, wash'),
  ladder: t('Ladder, roof, climb'),
  helmet: t('Helmet, building site, safety'),
  drill: t('Drill, machine'),
  scissors: t('Scissors, hair, hairdresser, barber, cut, tailor'),
  needle: t('Needle and thread, sewing, tailor'),
  tap: t('Tap, faucet, water, plumber, bath'),
  plug: t('Plug, electricity, socket'),
  bulb: t('Light bulb, lamp, idea, light'),
  battery: t('Battery, charge, energy'),
  toolbox: t('Toolbox, repair, service'),
  // Shop and money
  basket: t('Basket, shopping, cart, trolley, shop'),
  box: t('Box, parcel, package, product'),
  truck: t('Truck, van, lorry, delivery, transport, shipping'),
  coin: t('Coin, money, cash, price'),
  tag: t('Tag, price, offer, label'),
  gift: t('Gift, present, voucher'),
  chart: t('Chart, growth, statistics'),
  card: t('Bank card, pay, credit card'),
  wallet: t('Wallet, money, purse'),
  receipt: t('Receipt, invoice, bill'),
  percent: t('Percent, discount, sale'),
  scales: t('Scales, law, justice, weight'),
  bag: t('Shopping bag, shop, buy'),
  bank: t('Bank, finance, court'),
  safe: t('Safe, savings, secure'),
  document: t('Document, paper, file, contract, download'),
  folder: t('Folder, files'),
  clipboard: t('Clipboard, checklist, form'),
  stamp: t('Stamp, official, approved'),
  // Eating and drinking
  cup: t('Cup, coffee, tea, break'),
  cutlery: t('Knife and fork, restaurant, food, menu'),
  pot: t('Pot, cooking, kitchen'),
  bread: t('Bread, bakery'),
  apple: t('Apple, fruit, healthy'),
  carrot: t('Carrot, vegetables, vegan'),
  fish: t('Fish, sea'),
  egg: t('Egg, breakfast'),
  cake: t('Cake, birthday, pastry, sweets'),
  pizza: t('Pizza, fast food'),
  glass: t('Wine glass, wine, bar'),
  bottle: t('Bottle, drink'),
  mug: t('Beer mug, beer, pub'),
  icecream: t('Ice cream, dessert'),
  chefhat: t('Chef’s hat, cook, catering'),
  // On the way
  car: t('Car, taxi, garage, drive'),
  bus: t('Bus, transport'),
  train: t('Train, railway, station'),
  plane: t('Aeroplane, airplane, flight, travel'),
  ship: t('Ship, ferry, cruise'),
  bicycle: t('Bicycle, bike, cycling'),
  scooter: t('Scooter, moped'),
  suitcase: t('Suitcase, travel, holiday'),
  bed: t('Bed, hotel, sleep, overnight'),
  tent: t('Tent, camping, outdoor'),
  mountain: t('Mountain, hiking, alps'),
  anchor: t('Anchor, harbour, sailing'),
  fuel: t('Fuel pump, petrol, gas station'),
  parking: t('Parking, car park'),
  wheel: t('Wheel, tyre, tire'),
  // Nature and weather
  leaf: t('Leaf, nature, organic, green'),
  sun: t('Sun, summer, weather'),
  tree: t('Tree, forest, garden'),
  flower: t('Flower, florist, spring'),
  sprout: t('Sprout, growth, plant'),
  drop: t('Drop, water, oil, clean'),
  cloud: t('Cloud, weather, online'),
  snow: t('Snowflake, winter, cold, cooling'),
  moon: t('Moon, night'),
  waves: t('Waves, sea, swimming'),
  paw: t('Paw, dog, cat, pet, animal, vet'),
  bird: t('Bird, freedom'),
  // Health, sport, free time
  camera: t('Camera, photo, picture'),
  music: t('Music, sound, event'),
  book: t('Book, read, learn, guide'),
  stethoscope: t('Stethoscope, doctor, practice'),
  pill: t('Pill, tablet, medicine, pharmacy, chemist'),
  tooth: t('Tooth, dentist'),
  firstaid: t('First aid, hospital, medical'),
  heartbeat: t('Heartbeat, health, pulse'),
  ball: t('Ball, football, sport, club'),
  dumbbell: t('Dumbbell, fitness, gym'),
  bath: t('Bath, spa, wellness'),
  trophy: t('Trophy, win, prize'),
  dice: t('Dice, game, luck'),
  ticket: t('Ticket, event, admission'),
  microphone: t('Microphone, concert, podcast'),
  film: t('Film, cinema, video'),
  palette: t('Palette, art, painting'),
  // Computers
  computer: t('Computer, laptop, screen'),
  mobile: t('Mobile phone, smartphone, cell phone, app'),
  wifi: t('Wireless, wifi, internet'),
  printer: t('Printer, print, copy'),
  download: t('Download, save'),
  chip: t('Chip, electronics, technology'),
  rocket: t('Rocket, start, launch, fast'),
})

export const drawingWords = () => ({
  hills: t('Hills, landscape, road, nature'),
  bike: t('Bicycle, bike'),
  cargo: t('Cargo bike, transport'),
  kids: t('Child’s bicycle, children'),
  workshop: t('Workshop, tools, repair'),
  street: t('Street, town, shops, houses'),
  parts: t('Cogs, parts, technology'),
  streets: t('Map, streets, town'),
  fields: t('Fields, landscape, nature, sun'),
  counter: t('Shop counter, shelf, store'),
  table: t('Laid table, food, restaurant, coffee'),
  bench: t('Workbench, tools, craft, repair'),
  desk: t('Desk, office, advice, work'),
  garden: t('Garden, calm, wellness, health'),
  gathering: t('Gathering, people, party, club'),
})
// What a sign or a drawing is called. One without a line of words has its raw name, so a new one is never lost.
export const firstWord = (words, name) => (words[name] ? words[name].split(',')[0].trim() : name)

const typedWords = (asked) => plainly(asked).split(/[\s,]+/u).filter(Boolean)

// How things are found by what was typed: a function that tells of the texts of one whether it fits. `known`: the texts of each there
// is. One fits that has every word as it was typed. Only where none does, a last letter may be another, as finds() lets it: then
// "cameras" finds the camera, and "leaf" does not find what is good for learning.
export function finderOf(asked, known) {
  const words = typedWords(asked)
  const hasAll = (...texts) => {
    const said = texts.filter(Boolean).map(plainly)
    return words.every((word) => said.some((text) => text.includes(word)))
  }
  return known.some((texts) => hasAll(...texts)) ? hasAll : (...texts) => finds(asked, ...texts)
}

// How far something is from what was typed; the nearest, 0, comes first. For each word: it is one of its name, one of all it is found
// by (`said`), it begins one of its name, or one of all, or it only stands inside one: "car" is the car before the car park, the carrot
// and the warning to be careful. A word that stands nowhere counts without its last letter, as finds() found it: "cars".
export function distanceOf(asked, name, said) {
  const [own, all] = [name, said].map((text) => plainly(text).split(/[^\p{L}\p{N}]+/u))
  const begins = (words, typed) => words.some((word) => word.startsWith(typed))
  const found = (typed) => (plainly(said).includes(typed) ? typed : typed.slice(0, -1))
  const steps = [(typed) => own.includes(typed), (typed) => all.includes(typed), (typed) => begins(own, typed), (typed) => begins(all, typed), () => true]
  return typedWords(asked).map(found).reduce((sum, typed) => sum + steps.findIndex((fits) => fits(typed)), 0)
}

// The signs as they are shown together, [name of the group, names of its signs]. Each stands in one of them.
export const signGroups = () => [
  [t('Everyday'), ['tick', 'star', 'heart', 'question', 'cross', 'plus', 'minus', 'info', 'warning', 'bell', 'pin', 'flag', 'bookmark', 'search', 'eye', 'arrow', 'link', 'quote', 'smile', 'thumb']],
  [t('People and talking'), ['person', 'people', 'hands', 'speech', 'phone', 'mail', 'child', 'baby', 'headset', 'letter', 'megaphone', 'medal', 'crown']],
  [t('Places and time'), ['place', 'house', 'globe', 'clock', 'calendar', 'map', 'compass', 'signpost', 'door', 'shop', 'factory', 'office', 'school', 'church', 'bridge', 'hourglass', 'stopwatch', 'castle']],
  [t('Trade and tools'), ['wrench', 'gear', 'brush', 'flash', 'flame', 'key', 'lock', 'shield', 'hammer', 'screwdriver', 'saw', 'ruler', 'pencil', 'roller', 'bucket', 'ladder', 'helmet', 'drill', 'scissors', 'needle', 'tap', 'plug', 'bulb', 'battery', 'toolbox']],
  [t('Shop and money'), ['basket', 'box', 'truck', 'coin', 'tag', 'gift', 'chart', 'card', 'wallet', 'receipt', 'percent', 'scales', 'bag', 'bank', 'safe', 'document', 'folder', 'clipboard', 'stamp']],
  [t('Eating and drinking'), ['cup', 'cutlery', 'pot', 'bread', 'apple', 'carrot', 'fish', 'egg', 'cake', 'pizza', 'glass', 'bottle', 'mug', 'icecream', 'chefhat']],
  [t('On the way'), ['car', 'bus', 'train', 'plane', 'ship', 'bicycle', 'scooter', 'suitcase', 'bed', 'tent', 'mountain', 'anchor', 'fuel', 'parking', 'wheel']],
  [t('Nature and weather'), ['leaf', 'sun', 'tree', 'flower', 'sprout', 'drop', 'cloud', 'snow', 'moon', 'waves', 'paw', 'bird']],
  [t('Health, sport, free time'), ['camera', 'music', 'book', 'stethoscope', 'pill', 'tooth', 'firstaid', 'heartbeat', 'ball', 'dumbbell', 'bath', 'trophy', 'dice', 'ticket', 'microphone', 'film', 'palette']],
  [t('Computers'), ['computer', 'mobile', 'wifi', 'printer', 'download', 'chip', 'rocket']],
]
