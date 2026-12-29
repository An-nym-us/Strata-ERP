// Values that came by different ways compared by what they say: the server and the database put the keys of an object in an
// order of their own.
const sorted = (key, value) => (value && typeof value === 'object' && !Array.isArray(value) ? Object.fromEntries(Object.keys(value).sort().map((name) => [name, value[name]])) : value)

export const copy = (value) => JSON.parse(JSON.stringify(value))
export const written = (value) => JSON.stringify(value, sorted)
export const same = (one, other) => written(one) === written(other)
