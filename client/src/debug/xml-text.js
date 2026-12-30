// What a view's XML text is made of for the debug editor: the coloured pieces it is cut into,
// the line and column of a place in it, and the spaces a new line begins with. No screen, no server.

// The text a value stands for: nothing for a missing one, its string otherwise.
function textOf(value) {
  return String(value ?? '')
}

// The position in the text: a number of its units from the start, inside its bounds.
function positionIn(value, length) {
  const number = Number(value)
  return Number.isFinite(number) ? Math.min(Math.max(Math.trunc(number), 0), length) : 0
}

// The whole number a line or column stands for, at least one.
function wholeAtLeastOne(value) {
  const number = Number(value)
  return Number.isFinite(number) ? Math.max(Math.trunc(number), 1) : 1
}

function isSpace(code) {
  return code === 32 || code === 9 || code === 10 || code === 13 || code === 12
}

function isNameStart(code) {
  return (code >= 65 && code <= 90) || (code >= 97 && code <= 122) || code === 95 || code === 58 || code >= 128
}

function isNameChar(code) {
  return isNameStart(code) || (code >= 48 && code <= 57) || code === 45 || code === 46
}

function addPiece(pieces, kind, source, from, to) {
  if (to > from) {
    pieces.push({ kind, text: source.slice(from, to) })
  }
}

// Where the name that starts at `from` ends.
function nameEnd(source, from) {
  let at = from + 1
  while (at < source.length && isNameChar(source.charCodeAt(at))) {
    at += 1
  }
  return at
}

// Where a declaration (`<!...>`) ends, its quotes respected; the end of the text when it never closes.
function declarationEnd(source, from) {
  let quote = 0
  for (let at = from; at < source.length; at += 1) {
    const code = source.charCodeAt(at)
    if (quote) {
      if (code === quote) {
        quote = 0
      }
    } else if (code === 34 || code === 39) {
      quote = code
    } else if (code === 62) {
      return at + 1
    }
  }
  return source.length
}

// Cuts the quoted value that starts at `at` into one value piece, closed or not; returns its end.
function cutQuoted(source, pieces, at) {
  const quote = source.charCodeAt(at)
  let end = at + 1
  while (end < source.length && source.charCodeAt(end) !== quote) {
    end += 1
  }
  if (end < source.length) {
    end += 1
  }
  addPiece(pieces, 'value', source, at, end)
  return end
}

// Cuts a value without quotes into a value piece; returns its end.
function cutBare(source, pieces, at) {
  let end = at + 1
  while (end < source.length) {
    const code = source.charCodeAt(end)
    if (isSpace(code) || code === 62 || code === 60) {
      break
    }
    if (code === 47 && source.charCodeAt(end + 1) === 62) {
      break
    }
    end += 1
  }
  addPiece(pieces, 'value', source, at, end)
  return end
}

// Cuts the stray punctuation of a tag body that is none of its names, values or delimiters.
function cutStray(source, pieces, at) {
  let end = at + 1
  while (end < source.length) {
    const code = source.charCodeAt(end)
    if (isSpace(code) || code === 62 || code === 60 || code === 61 || code === 34 || code === 39 || isNameStart(code)) {
      break
    }
    if (code === 47 && source.charCodeAt(end + 1) === 62) {
      break
    }
    end += 1
  }
  addPiece(pieces, 'other', source, at, end)
  return end
}

// Cuts a tag's body after its name, up to and including its closing `>`, `?>` or `/>`. Returns
// where it ended; a body that never closes stops at the next `<` or the end of the text.
function cutTagBody(source, pieces, from, instruction) {
  const {length} = source
  let at = from
  let valueNext = false
  while (at < length) {
    const code = source.charCodeAt(at)
    if (code === 62) {
      addPiece(pieces, 'other', source, at, at + 1)
      return at + 1
    }
    if (instruction && code === 63 && source.charCodeAt(at + 1) === 62) {
      addPiece(pieces, 'other', source, at, at + 2)
      return at + 2
    }
    if (code === 47 && source.charCodeAt(at + 1) === 62) {
      addPiece(pieces, 'other', source, at, at + 2)
      return at + 2
    }
    if (code === 60) {
      return at
    }
    if (isSpace(code)) {
      let end = at + 1
      while (end < length && isSpace(source.charCodeAt(end))) {
        end += 1
      }
      addPiece(pieces, 'other', source, at, end)
      at = end
    } else if (code === 61) {
      addPiece(pieces, 'other', source, at, at + 1)
      valueNext = true
      at += 1
    } else if (code === 34 || code === 39) {
      at = cutQuoted(source, pieces, at)
      valueNext = false
    } else if (valueNext) {
      at = cutBare(source, pieces, at)
      valueNext = false
    } else if (isNameStart(code)) {
      const end = nameEnd(source, at)
      addPiece(pieces, 'name', source, at, end)
      at = end
    } else {
      at = cutStray(source, pieces, at)
      valueNext = false
    }
  }
  return at
}

// Cuts the markup that begins at `<` into its tag and attribute names, quoted or bare values
// and the punctuation between them. Returns where the markup ended: a broken one stops at the
// next `<` or at the end of the text, never swallowing the markup after it.
function cutMarkup(source, pieces, start) {
  const instruction = source.charCodeAt(start + 1) === 63
  const closing = source.charCodeAt(start + 1) === 47
  if (!instruction && !closing && !isNameStart(source.charCodeAt(start + 1))) {
    addPiece(pieces, 'other', source, start, start + 1)
    return start + 1
  }
  const prefix = instruction || closing ? 2 : 1
  addPiece(pieces, 'other', source, start, start + prefix)
  let at = start + prefix
  if (at < source.length && isNameStart(source.charCodeAt(at))) {
    const end = nameEnd(source, at)
    addPiece(pieces, 'tag', source, at, end)
    at = end
  }
  return cutTagBody(source, pieces, at, instruction)
}

// The text cut into pieces in order: tag and attribute names, values, comments, text and the
// rest. Joined together they are always exactly the text given, however broken it is.
export function piecesOf(text) {
  const source = textOf(text)
  const pieces = []
  const {length} = source
  let at = 0
  while (at < length) {
    if (source.charCodeAt(at) !== 60) {
      let next = source.indexOf('<', at)
      if (next < 0) {
        next = length
      }
      addPiece(pieces, 'text', source, at, next)
      at = next
      continue
    }
    if (source.startsWith('<!--', at)) {
      const found = source.indexOf('-->', at + 4)
      const end = found < 0 ? length : found + 3
      addPiece(pieces, 'comment', source, at, end)
      at = end
      continue
    }
    if (source.startsWith('<![CDATA[', at)) {
      addPiece(pieces, 'other', source, at, at + 9)
      const found = source.indexOf(']]>', at + 9)
      const end = found < 0 ? length : found
      addPiece(pieces, 'text', source, at + 9, end)
      if (found >= 0) {
        addPiece(pieces, 'other', source, end, end + 3)
      }
      at = found < 0 ? length : found + 3
      continue
    }
    if (source.startsWith('<!', at)) {
      const end = declarationEnd(source, at + 2)
      addPiece(pieces, 'other', source, at, end)
      at = end
      continue
    }
    at = cutMarkup(source, pieces, at)
  }
  return pieces
}

// The line and column a position is at, both counted from one. A CRLF pair ends one line.
export function lineOf(text, position) {
  const source = textOf(text)
  const limit = positionIn(position, source.length)
  let line = 1
  let column = 1
  let at = 0
  while (at < limit) {
    const code = source.charCodeAt(at)
    if (code === 13) {
      if (source.charCodeAt(at + 1) === 10) {
        if (at + 1 < limit) {
          at += 2
          line += 1
          column = 1
        } else {
          at += 1
          column += 1
        }
        continue
      }
      at += 1
      line += 1
      column = 1
      continue
    }
    if (code === 10) {
      at += 1
      line += 1
      column = 1
      continue
    }
    at += 1
    column += 1
  }
  return { line, column }
}

// Where the first line break at or after `from` starts, or -1 when the text has none.
function breakStart(source, from) {
  for (let at = from; at < source.length; at += 1) {
    const code = source.charCodeAt(at)
    if (code === 10 || code === 13) {
      return at
    }
  }
  return -1
}

// The position of a line and column, both counted from one. A column past its line is the end
// of that line; a line past the text is the end of the text.
export function placeOf(text, line, column) {
  const source = textOf(text)
  const wantedLine = wholeAtLeastOne(line)
  const wantedColumn = wholeAtLeastOne(column)
  let at = 0
  let current = 1
  while (current < wantedLine) {
    const end = breakStart(source, at)
    if (end < 0) {
      return source.length
    }
    at = end + (source.charCodeAt(end) === 13 && source.charCodeAt(end + 1) === 10 ? 2 : 1)
    current += 1
  }
  const next = breakStart(source, at)
  const lineEnd = next < 0 ? source.length : next
  return at + Math.min(wantedColumn - 1, lineEnd - at)
}

// Whether a line opens an element that its own text does not close: a tag inside a comment or
// an attribute's value is no tag, and a self-closing one closes itself.
function hasOpenTag(line) {
  const pieces = piecesOf(line)
  const open = []
  let at = 0
  while (at < pieces.length) {
    const piece = pieces[at]
    if (piece.kind !== 'other' || (piece.text !== '<' && piece.text !== '</')) {
      at += 1
      continue
    }
    const tag = pieces[at + 1]
    if (!tag || tag.kind !== 'tag') {
      at += 1
      continue
    }
    const opening = piece.text === '<'
    at += 2
    let closed = false
    let selfClosing = false
    while (at < pieces.length) {
      const step = pieces[at]
      if (step.kind === 'other' && (step.text === '>' || step.text === '/>')) {
        closed = true
        selfClosing = step.text === '/>'
        at += 1
        break
      }
      if (step.kind === 'other' && (step.text === '<' || step.text === '</' || step.text === '<?')) {
        break
      }
      at += 1
    }
    if (!closed) {
      continue
    }
    if (!opening) {
      const found = open.lastIndexOf(tag.text)
      if (found >= 0) {
        open.length = found
      }
    } else if (!selfClosing) {
      open.push(tag.text)
    }
  }
  return open.length > 0
}

// The spaces a new line begins with: those the line before it begins with, and four more when
// that line opens a tag it does not close on itself.
export function indentAfter(text, position) {
  const source = textOf(text)
  const limit = positionIn(position, source.length)
  let start = 0
  let at = 0
  while (at < limit) {
    const code = source.charCodeAt(at)
    if (code === 13 && source.charCodeAt(at + 1) === 10) {
      if (at + 1 < limit) {
        at += 2
        start = at
        continue
      }
      break
    }
    if (code === 13 || code === 10) {
      at += 1
      start = at
      continue
    }
    at += 1
  }
  let end = start
  while (end < source.length) {
    const code = source.charCodeAt(end)
    if (code === 13 || code === 10) {
      break
    }
    end += 1
  }
  const line = source.slice(start, end)
  let lead = 0
  while (lead < line.length && (line.charCodeAt(lead) === 32 || line.charCodeAt(lead) === 9)) {
    lead += 1
  }
  const indent = line.slice(0, lead)
  return hasOpenTag(line) ? `${indent}    ` : indent
}
