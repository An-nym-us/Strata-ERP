// The program of a dashboard's page in the ERP (ir.client.screen, Dashboard.cpp). It only fetches the page itself: what is fetched so
// brings its stylesheet along.
export const mount = async (element, screen) => (await import('./reader.js')).mount(element, screen)
