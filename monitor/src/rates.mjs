// Rates from a Strata server's own counts over the time since its previous report, never over a fixed window.

// Milliseconds of a date-time value, or null when it cannot be read.
function usableMilliseconds(value) {
  const milliseconds = value instanceof Date ? value.getTime() : typeof value === 'number' ? value : Date.parse(value)
  return Number.isFinite(milliseconds) ? milliseconds : null
}

// What the hub keeps of an accepted report for the next one: its arrival time and the report's own sent_at.
export function reportTiming(report, arrivedAt) {
  return { arrivedAt: usableMilliseconds(arrivedAt), sentAt: usableMilliseconds(report?.sent_at) }
}

// Seconds a report's counts cover: sent_at minus the previous sent_at, or the time between arrivals when sent_at
// did not move forward (the same second, or a clock step), or null when this is the first report the hub knows.
export function reportWindowSeconds(previous, report, arrivedAt) {
  if (!previous) {
    return null
  }
  const sentAt = usableMilliseconds(report?.sent_at)
  const previousSentAt = usableMilliseconds(previous.sentAt)
  if (sentAt !== null && previousSentAt !== null) {
    const betweenSent = (sentAt - previousSentAt) / 1000
    if (betweenSent > 0) {
      return betweenSent
    }
  }
  const arrival = usableMilliseconds(arrivedAt)
  const previousArrival = usableMilliseconds(previous.arrivedAt)
  if (arrival !== null && previousArrival !== null) {
    const betweenArrivals = (arrival - previousArrival) / 1000
    if (betweenArrivals > 0) {
      return betweenArrivals
    }
  }
  return null
}

// Divides one count by the seconds its report covers, or null when no positive window is known.
function perSecond(count, seconds) {
  return typeof count === 'number' && Number.isFinite(count) && Number.isFinite(seconds) && seconds > 0 ? count / seconds : null
}

// A copy of a report with its request and error rates per second stored under requests; first reports carry null.
export function withReportRates(report, seconds) {
  if (!report?.requests || typeof report.requests !== 'object') {
    return report
  }
  const windowSeconds = Number.isFinite(seconds) && seconds > 0 ? seconds : null
  const requests = {
    ...report.requests,
    window_seconds: windowSeconds,
    per_second: perSecond(report.requests.count, windowSeconds),
    errors_4xx_per_second: perSecond(report.requests.errors_4xx, windowSeconds),
    errors_5xx_per_second: perSecond(report.requests.errors_5xx, windowSeconds),
  }
  return { ...report, requests }
}
