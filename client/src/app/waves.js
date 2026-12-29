// The home screen's moving background: a field of small dots that rolls slowly in waves, seen from above, with light
// where the waves crest, on a dark ground (the owner's picture, 2026-12-16: an ambient flow, calm enough for an
// office). Drawn with WebGL, all on the graphics card: each dot's height is worked out there from the time.
// Without a graphics card (a remote desktop, a virtual computer) the processors draw it, and kept ten of them busy for as long
// as the home screen was open: there one picture of it stands still.
// startWaves() gives { change, stop }, or null where WebGL cannot draw it (a still gradient shows then).

// The colours each choice paints with, across the screen from left to right (red, green, blue from 0 to 1).
export const waveColours = {
  // after Destiny 2's Dreaming City, the owner's choice (2026-12-16): violet, blossom pink, aqua
  dreaming: [[0.55, 0.32, 0.95], [0.95, 0.5, 0.85], [0.3, 0.88, 0.9]],
  copper: [[0.95, 0.55, 0.22], [0.85, 0.38, 0.16], [1.0, 0.76, 0.45]],
  ocean: [[0.08, 0.45, 0.95], [0.1, 0.75, 0.9], [0.25, 0.95, 0.85]],
  aurora: [[0.15, 0.9, 0.55], [0.35, 0.5, 1.0], [0.7, 0.35, 0.95]],
}
// How fast the waves roll. Even lively is slow: it is a background for work, not a show.
const speeds = { calm: 0.12, normal: 0.22, lively: 0.4 } // slowed twice at the owner's word (2026-12-16)
// The dots lie on the ground 0.02 apart along a row: far away they crowd together and glow.
const ACROSS = 880 // dots in a row
const DEEP = 160 // rows, from near to far

const vertexShader = `
attribute vec2 place; // across and into the distance, each from 0 to 1
uniform float time;
uniform float aspect;
uniform float dotSize;
uniform vec3 pointer; // where the pointer is on the screen, and how much it lifts the waves there
uniform vec3 colourLeft;
uniform vec3 colourMiddle;
uniform vec3 colourRight;
varying vec3 colour;
varying float light;

float heightAt(float x, float z, float t) {
  return 0.55 * sin(x * 0.42 + t * 0.5 + z * 0.3)
    + 0.35 * sin(z * 0.75 - t * 0.35 + x * 0.22)
    + 0.16 * sin((x - z) * 1.05 + t * 0.7)
    + 0.05 * sin(x * 2.1 + z * 1.5 - t * 0.9);
}

void main() {
  float depth = 0.8 * pow(9.5, place.y); // rows further apart the further they are
  float x = (place.x - 0.5) * 17.6 * max(1.0, aspect / 1.8);
  float z = depth;
  float h = heightAt(x, z, time);
  float across = x * 1.6 / depth / aspect;
  vec2 ground = vec2(across, 0.55 - 2.56 / depth);
  float near = distance(ground * vec2(aspect, 1.0), pointer.xy * vec2(aspect, 1.0));
  h += pointer.z * 0.35 * exp(-near * near * 6.0);
  float slope = length(vec2(heightAt(x + 0.05, z, time) - heightAt(x - 0.05, z, time), heightAt(x, z - 0.05, time) - heightAt(x, z + 0.05, time)));
  vec2 screen = vec2(across, 0.55 - 1.6 * (1.6 - h) / depth);
  gl_Position = vec4(screen, 0.0, 1.0);
  gl_PointSize = max(1.0, dotSize * 2.0 / depth);
  float side = clamp(0.5 + across * 0.5 + 0.15 * sin(time * 0.1 + place.y * 3.0), 0.0, 1.0);
  colour = side < 0.5 ? mix(colourLeft, colourMiddle, side * 2.0) : mix(colourMiddle, colourRight, side * 2.0 - 1.0);
  float crest = 0.6 * smoothstep(0.2, 0.9, h) + 1.5 * smoothstep(0.01, 0.05, slope) * smoothstep(-0.2, 0.6, h);
  float fade = 1.0 - smoothstep(0.7, 1.0, place.y);
  light = (0.22 + 1.5 * clamp(crest, 0.0, 1.5)) * fade;
}
`
const fragmentShader = `
precision mediump float;
varying vec3 colour;
varying float light;
void main() {
  float edge = length(gl_PointCoord - 0.5) * 2.0;
  float inside = 1.0 - smoothstep(0.45, 1.0, edge);
  gl_FragColor = vec4(colour * light * inside, 1.0);
}
`

function makeProgram(gl) {
  const program = gl.createProgram()
  for (const [type, source] of [[gl.VERTEX_SHADER, vertexShader], [gl.FRAGMENT_SHADER, fragmentShader]]) {
    const shader = gl.createShader(type)
    gl.shaderSource(shader, source)
    gl.compileShader(shader)
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      return null
    }
    gl.attachShader(program, shader)
  }
  gl.linkProgram(program)
  return gl.getProgramParameter(program, gl.LINK_STATUS) ? program : null
}

// The dots' places, each once: across and into the distance, from 0 to 1.
function makeDots(gl, program) {
  const places = new Float32Array(ACROSS * DEEP * 2)
  for (let row = 0; row < DEEP; row += 1) {
    for (let column = 0; column < ACROSS; column += 1) {
      const at = ((row * ACROSS) + column) * 2
      places[at] = column / (ACROSS - 1)
      places[at + 1] = row / (DEEP - 1)
    }
  }
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer())
  gl.bufferData(gl.ARRAY_BUFFER, places, gl.STATIC_DRAW)
  const place = gl.getAttribLocation(program, 'place')
  gl.enableVertexAttribArray(place)
  gl.vertexAttribPointer(place, 2, gl.FLOAT, false, 0, 0)
}

export function startWaves(canvas, choice) {
  const drawnWith = (more) => canvas.getContext('webgl', { alpha: false, antialias: false, preserveDrawingBuffer: false, ...more })
  const card = drawnWith({ failIfMajorPerformanceCaveat: true }) // nothing where the processors would draw
  const gl = card || drawnWith({})
  const program = gl && makeProgram(gl)
  if (!program) {
    return null
  }
  gl.useProgram(program)
  makeDots(gl, program)
  gl.enable(gl.BLEND)
  gl.blendFunc(gl.ONE, gl.ONE) // dots that overlap in the distance add up to a glow
  const where = Object.fromEntries(['time', 'aspect', 'dotSize', 'pointer', 'colourLeft', 'colourMiddle', 'colourRight'].map((name) => [name, gl.getUniformLocation(program, name)]))
  const still = window.matchMedia('(prefers-reduced-motion: reduce)')
  const run = { choice, frame: 0, last: performance.now(), time: 40, pointer: { x: 0, y: -2, lift: 0 }, aimed: { x: 0, y: -2, lift: 0 } }
  const draw = () => {
    const ratio = window.devicePixelRatio || 1
    const width = Math.floor(canvas.clientWidth * ratio)
    const height = Math.floor(canvas.clientHeight * ratio)
    if (canvas.width !== width || canvas.height !== height) {
      canvas.width = width
      canvas.height = height
    }
    gl.viewport(0, 0, width, height)
    gl.clearColor(0.012, 0.016, 0.03, 1)
    gl.clear(gl.COLOR_BUFFER_BIT)
    const colours = waveColours[run.choice.colours] || waveColours.dreaming
    colours.forEach((one, at) => gl.uniform3fv(where[['colourLeft', 'colourMiddle', 'colourRight'][at]], one))
    gl.uniform1f(where.time, run.time)
    gl.uniform1f(where.aspect, width / Math.max(1, height))
    gl.uniform1f(where.dotSize, 2.2 * ratio)
    gl.uniform3f(where.pointer, run.pointer.x, run.pointer.y, run.choice.followsMouse ? run.pointer.lift : 0)
    gl.drawArrays(gl.POINTS, 0, ACROSS * DEEP)
  }
  const schedule = (picture) => {
    if (!run.frame && !document.hidden && card && !still.matches) {
      run.frame = requestAnimationFrame(picture)
    }
  }
  const frame = (now) => {
    run.frame = 0
    const seconds = Math.min((now - run.last) / 1000, 0.1)
    run.last = now
    run.time += seconds * (speeds[run.choice.speed] || speeds.calm)
    for (const key of ['x', 'y', 'lift']) { // the pointer's pull follows it gently
      run.pointer[key] += (run.aimed[key] - run.pointer[key]) * Math.min(1, seconds * 3)
    }
    draw()
    schedule(frame)
  }
  const moved = (event) => {
    const box = canvas.getBoundingClientRect()
    run.aimed = { x: (((event.clientX - box.left) / box.width) * 2) - 1, y: 1 - (((event.clientY - box.top) / box.height) * 2), lift: 1 }
  }
  const shown = () => {
    run.last = performance.now()
    schedule(frame)
  }
  window.addEventListener('pointermove', moved, { passive: true })
  document.addEventListener('visibilitychange', shown)
  window.addEventListener('resize', draw)
  draw() // a first picture, also for who wants no motion
  schedule(frame)
  return {
    change(next) {
      run.choice = next
      draw()
    },
    stop() {
      cancelAnimationFrame(run.frame)
      window.removeEventListener('pointermove', moved)
      document.removeEventListener('visibilitychange', shown)
      window.removeEventListener('resize', draw)
      const lose = gl.getExtension('WEBGL_lose_context')
      if (lose) {
        lose.loseContext()
      }
    },
  }
}
