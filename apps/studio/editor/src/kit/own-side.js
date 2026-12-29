// The side that is open (the screens, a website's pages): the frame gives it once, and every part of it asks here for it,
// however deep it stands. None is handed it by the one that draws it.
import { inject, provide } from 'vue'

const OPEN_SIDE = Symbol('the side that is open')

// For the frame's setup(). `open()`: the side that is open at that moment.
export const giveSide = (open) => provide(OPEN_SIDE, open)

// For the setup() of a part. The frame draws every part anew for another side, so what a part is given here stays its own.
export const useSide = () => inject(OPEN_SIDE)()
