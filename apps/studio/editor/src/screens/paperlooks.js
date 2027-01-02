// The choices there are for how a printed document looks: the colours, the sizes of letters and of paper, the free edge round it, and what
// the lines of a table go by. Each is a closed list, as the server takes no other kinds of them (PaperChanges.cpp).
import { t } from '@client/shared/texts.js'

// Colours that can be read on white paper, and pale ones to stand behind words: [value, what it is called].
export const colors = () => [['#1f4e79', t('dark blue')], ['#2e75b6', t('blue')], ['#1e7b6f', t('green blue')], ['#2e7d32', t('green')], ['#8a6d00', t('dark yellow')], ['#b45309', t('orange')], ['#b3261e', t('red')], ['#7b2d8b', t('purple')], ['#595f69', t('grey')]]
export const grounds = () => [['#eef3f8', t('pale blue')], ['#e8f5ee', t('pale green')], ['#fdf6e3', t('pale yellow')], ['#fdeeee', t('pale red')], ['#f5effa', t('pale purple')], ['#f0f1f3', t('pale grey')]]
export const calledColor = (value) => [...colors(), ...grounds()].find(([color]) => color === value.toLowerCase())?.[1] || t('a colour of its own')

export const sizeWords = () => ({ small: t('small'), normal: t('usual'), large: t('large'), larger: t('larger'), largest: t('largest') })

// Where something stands between the two edges, each with its picture.
export const sideChoices = () => [['', t('At the left'), 'left'], ['middle', t('In the middle'), 'middle'], ['right', t('At the right'), 'right']]
export const sideOf = (node) => (node.attrs.align === 'left' ? '' : node.attrs.align || '')

// Sheets of paper in millimetres.
const PAPERS = [['210x297', 'A4'], ['148x210', 'A5'], ['297x420', 'A3'], ['216x279', 'Letter'], ['216x356', 'Legal']]
export const calledPaper = (value) => PAPERS.find(([size]) => size === value)?.[1] || t('{0} by {1} millimetres', ...value.split('x'))
// A list to choose from with what is set now, where that is none of it: an app may have said something else.
const withOwn = (choices, value, called) => (!value || choices.some(([one]) => one === value) ? choices : [...choices, [value, called(value)]])
export const paperChoices = (value) => [['', t('As the company has it')], ...withOwn(PAPERS, value, calledPaper)]
export const marginChoices = (value) => [['', t('As usual')], ...withOwn([['10x10', t('Narrow')], ['20x20', t('Medium')], ['30x25', t('Wide')]], value, (own) => t('{0} millimetres at the sides', own.split('x')[0]))]

// How large one label of a sheet is (labelSheet in sheet.js), to the millimetre one can measure.
export const labelInWords = ({ wide, high }) => t('{0} x {1} mm', Math.round(wide), Math.round(high))
// How a sheet of labels is divided, by the attribute of its view: "4x12".
export const calledSheet = (labels) => t('{0} x {1}', ...labels.split('x'))

// How wide a column is, in hundredths of its table, and a QR code, in millimetres.
const SHARES = ['5', '10', '15', '20', '25', '30', '40', '50', '60', '70', '80']
const inPercent = (value) => t('{0} percent', value)
export const shareChoices = (value) => [['', t('As much as it gets')], ...withOwn(SHARES.map((share) => [share, inPercent(share)]), value, inPercent)]
export const squareChoices = (value) => [['15', t('Small')], ['', t('As usual')], ...withOwn([['40', t('Large')], ['60', t('Very large')]], value === '15' ? '' : value, (own) => t('{0} millimetres', own))]

// What the lines of a table go by, "price desc, name", as [{ name, down: the greatest first }], and back.
export const MOST_ORDERS = 3
export const orderOf = (written) =>
  (written || '').split(',').map((one) => one.trim()).filter(Boolean).map((one) => {
    const [name, way = ''] = one.split(/\s+/u)
    return { name, down: way.toLowerCase() === 'desc' }
  })
export const orderAs = (order) => order.map(({ name, down }) => (down ? `${name} desc` : name)).join(', ')
