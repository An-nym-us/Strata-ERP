// A dashboard's page in the ERP: starts it in the element the client gives, for as long as the person stays there. It is a program of
// its own beside the client, so it asks itself who is logged in, and follows what others save by itself.
import { createApp } from 'vue'

import { keepFollowing } from '@client/server/live.js'
import { followDevice } from '@client/shared/device.js'
import { begin } from '@client/shared/store.js'
import DashboardPage from './DashboardPage.vue'
import './dashboard.css'

export async function mount(element, { tag }) {
  followDevice()
  await begin()
  const shown = { dashboard: Number(tag.split('.').pop()) }
  const app = createApp(DashboardPage, shown)
  app.mount(element)
  const following = keepFollowing()
  following.start()
  return () => {
    following.stop()
    app.unmount()
  }
}
