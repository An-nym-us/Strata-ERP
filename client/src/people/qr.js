// Draws a text as a QR code (ISO/IEC 18004), for the one use there is: a phone reads the secret of
// two-factor login from the screen. Always one size (version 6: 41 by 41, level L) and one pattern over it
// (mask 0), which is what a text of up to 134 letters needs; nothing of it leaves the page.
const SIZE = 41
const DATA = 136 // bytes of data, in two blocks
const CHECK = 18 // bytes added to each block, from which a reader repairs what it misread
export const LONGEST = DATA - 2

// Multiplying in the field the check bytes are worked out in.
function times(left, right) {
  let product = 0
  for (let bit = 7; bit >= 0; bit -= 1) {
    product = (product << 1) ^ ((product >> 7) * 0x11d)
    product ^= ((right >> bit) & 1) * left
  }
  return product
}

// The check bytes of one block (Reed-Solomon).
function checkBytes(block) {
  const divisor = new Array(CHECK).fill(0)
  divisor[CHECK - 1] = 1
  for (let root = 1, step = 0; step < CHECK; step += 1, root = times(root, 2)) {
    for (let at = 0; at < CHECK; at += 1) {
      divisor[at] = times(divisor[at], root) ^ (divisor[at + 1] || 0)
    }
  }
  const left = new Array(CHECK).fill(0)
  for (const byte of block) {
    const factor = byte ^ left.shift()
    left.push(0)
    divisor.forEach((value, at) => (left[at] ^= times(value, factor)))
  }
  return left
}

// The text as the bytes of the code: what kind it is, its length, itself, filling, and the checks, the blocks interleaved.
function bytesOf(text) {
  const letters = [...new TextEncoder().encode(text)]
  if (letters.length > LONGEST) {
    throw new Error('too long for this QR code')
  }
  const half = [4, letters.length >> 4, letters.length & 15]
  for (const letter of letters) {
    half.push(letter >> 4, letter & 15)
  }
  half.push(0)
  const data = []
  for (let at = 0; at < half.length; at += 2) {
    data.push((half[at] << 4) | half[at + 1])
  }
  for (let fill = 0xec; data.length < DATA; fill ^= 0xec ^ 0x11) {
    data.push(fill)
  }
  const blocks = [data.slice(0, DATA / 2), data.slice(DATA / 2)]
  const checks = blocks.map(checkBytes)
  const woven = (pair) => pair[0].flatMap((byte, at) => [byte, pair[1][at]])
  return [...woven(blocks), ...woven(checks)]
}

// The parts every such code has: three corner squares, the small one, the dotted lines and what says the level and mask.
// A cell is true (dark), false (light) or null (free for the data).
function frame() {
  const cells = Array.from({ length: SIZE }, () => new Array(SIZE).fill(null))
  const put = (row, column, dark) => {
    if (row >= 0 && column >= 0 && row < SIZE && column < SIZE) {
      cells[row][column] = dark
    }
  }
  const square = (row, column, reach, light) => {
    for (let down = -reach; down <= reach; down += 1) {
      for (let across = -reach; across <= reach; across += 1) {
        put(row + down, column + across, !light.includes(Math.max(Math.abs(down), Math.abs(across))))
      }
    }
  }
  for (let at = 0; at < SIZE; at += 1) {
    put(6, at, at % 2 === 0)
    put(at, 6, at % 2 === 0)
  }
  square(3, 3, 4, [2, 4])
  square(3, SIZE - 4, 4, [2, 4])
  square(SIZE - 4, 3, 4, [2, 4])
  square(SIZE - 7, SIZE - 7, 2, [1])
  // Level L and mask 0 in fifteen bits: five that say it and ten that check it.
  const kind = 0b01000
  let rest = kind
  for (let step = 0; step < 10; step += 1) {
    rest = (rest << 1) ^ ((rest >> 9) * 0x537)
  }
  const bits = ((kind << 10) | rest) ^ 0x5412
  for (let at = 0; at < 15; at += 1) {
    const dark = ((bits >> at) & 1) === 1
    put(at < 6 ? at : at < 8 ? at + 1 : SIZE - 15 + at, 8, dark)
    put(8, at < 8 ? SIZE - 1 - at : at < 9 ? 7 : 14 - at, dark)
  }
  put(SIZE - 8, 8, true)
  return cells
}

// The code of a text: rows of true (dark) and false (light), without the light edge a reader needs around it.
export function qrCode(text) {
  const bytes = bytesOf(text)
  const cells = frame()
  let at = 0
  for (let right = SIZE - 1; right > 0; right -= 2) {
    right -= right === 6 ? 1 : 0 // the dotted line is no column of data
    const up = Math.floor((SIZE - 1 - right) / 2) % 2 === 0
    for (let step = 0; step < SIZE; step += 1) {
      const row = up ? SIZE - 1 - step : step
      for (const column of [right, right - 1]) {
        if (cells[row][column] === null) {
          const dark = at < bytes.length * 8 && ((bytes[at >> 3] >> (7 - (at & 7))) & 1) === 1
          cells[row][column] = dark !== ((row + column) % 2 === 0)
          at += 1
        }
      }
    }
  }
  return cells
}

// The same as one path of an SVG, one unit a cell.
export function qrPath(text) {
  return qrCode(text).map((row, down) => row.map((dark, across) => (dark ? `M${across} ${down}h1v1h-1z` : '')).join('')).join('')
}

// What an authenticator app reads: whose code it is, and the secret. A login too long to fit is cut: it is only a label.
export function phoneAddress(login, secret) {
  const rest = `?secret=${secret}&issuer=Strata`
  const start = 'otpauth://totp/Strata:'
  const signs = [...login]
  while ((start + encodeURIComponent(signs.join('')) + rest).length > LONGEST) {
    signs.pop()
  }
  return start + encodeURIComponent(signs.join('')) + rest
}
