// The fields of the records on a screen, as people are offered them in a list.

const PICTURES = { char: 'text', text: 'words', html: 'words', integer: 'number', float: 'number', monetary: 'coin', boolean: 'tick', date: 'clock', datetime: 'clock', selection: 'choice', many2one: 'link', many2many: 'tag', one2many: 'bars', image: 'picture', binary: 'form' }
// The icon (kit/icons.js) that says what a field holds.
export const pictureFor = (field) => PICTURES[field?.type] || 'text'

// What the program notes about every record by itself: rarely wanted.
export const isKept = (field) => /^(create|write|activity|message|attachment)_/u.test(field.name)

// The field a new rule is about until another is chosen: what a record is called, or the first that people fill in themselves.
export const askedFirst = (fields) => fields.find((field) => field.name === 'name') || fields.find((field) => field.type === 'char' && !isKept(field)) || fields.find((field) => !isKept(field)) || fields[0]
