// The source-name rule shared by monitor.conf watches and report senders.
const SOURCE_NAME_PATTERN = /^[A-Za-z0-9._-]{1,64}$/u
const RESERVED_SOURCE_NAMES = new Set(['.', '..'])

// Says whether a name can identify a source in configuration, reports and URLs; dot segments would not survive URL parsing.
export function isValidSourceName(value) {
  return typeof value === 'string' && SOURCE_NAME_PATTERN.test(value) && !RESERVED_SOURCE_NAMES.has(value)
}
