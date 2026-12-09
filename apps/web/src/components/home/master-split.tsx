'use client'
import { useCallback, useEffect, useRef, useState } from 'react'
import { useT } from '@/lib/i18n/client'

/**
 * Hero illustration: one waveform, the mix on the left of the handle and the
 * same passage mastered on the right (louder, peaks held under the ceiling).
 * Drawn from a fixed shape, it shows what mastering does; it is not a measurement.
 */
const N = 180
const W = 1000
const H = 240
const MID = H / 2
const CEIL = 0.86 // the ceiling line, as a share of half the height

function seeded(i: number) {
  const x = Math.sin(i * 12.9898 + 78.233) * 43758.5453
  return x - Math.floor(x)
}

const BARS = Array.from({ length: N }, (_, i) => {
  const t = i / (N - 1)
  // a song-like envelope: intro, verse, a bigger chorus, a quieter bridge, a last chorus
  const env = 0.28 + 0.22 * Math.sin(t * Math.PI * 1.1) + (t > 0.32 && t < 0.52 ? 0.2 : 0) + (t > 0.7 && t < 0.93 ? 0.24 : 0)
  const kick = i % 6 === 0 ? 0.16 : 0
  const mix = Math.min(0.97, env * (0.62 + 0.5 * seeded(i)) + kick)
  // the master: gain, then peaks bent softly under the ceiling
  const master = CEIL * Math.tanh((mix * 1.9) / CEIL)
  return { mix, master }
})

const step = W / N
const bar = (v: number, i: number) => {
  const h = v * MID
  return <rect key={i} x={i * step + step * 0.2} y={MID - h} width={step * 0.6} height={h * 2} rx={step * 0.3} />
}
// built once: while the handle moves, only the clip paths and the lines change
const MIX_BARS = BARS.map((b, i) => bar(b.mix, i))
const MASTER_BARS = BARS.map((b, i) => bar(b.master, i))

// the illustration's two levels, for the readout under it
const MIX_LUFS = -19.6
const MASTER_LUFS = -11

/**
 * With `auto`, the handle sweeps slowly by itself while the figure is on screen, until
 * the visitor hovers, drags or uses the keyboard. Reduced motion keeps it still at the middle.
 */
export function MasterSplit({ auto = false }: { auto?: boolean }) {
  const t = useT()
  const [split, setSplit] = useState(0.5)
  const box = useRef<HTMLDivElement>(null)
  const held = useRef(false)    // hovered: pause
  const touched = useRef(false) // dragged or moved with the keyboard: stop for good

  useEffect(() => {
    if (!auto) return
    const mq = window.matchMedia('(prefers-reduced-motion: reduce)')
    let visible = false
    let frame = 0
    let phase = 0
    let last = 0
    const tick = (now: number) => {
      const dt = last ? Math.min(now - last, 64) : 0
      last = now
      if (visible && !held.current && !touched.current && !mq.matches && !document.hidden) {
        phase += dt / 1000
        setSplit(0.5 + 0.38 * Math.sin(phase * 0.9))
      }
      if (!touched.current) frame = requestAnimationFrame(tick)
    }
    const io = new IntersectionObserver(([e]) => { visible = e.isIntersecting })
    if (box.current) io.observe(box.current)
    frame = requestAnimationFrame(tick)
    return () => { cancelAnimationFrame(frame); io.disconnect() }
  }, [auto])

  const moveTo = useCallback((clientX: number) => {
    const r = box.current?.getBoundingClientRect()
    if (!r) return
    setSplit(Math.min(0.98, Math.max(0.02, (clientX - r.left) / r.width)))
  }, [])

  const x = split * W
  return (
    <figure className="select-none">
      <div ref={box} dir="ltr" className="relative cursor-ew-resize touch-none"
        onPointerEnter={(e) => { if (e.pointerType === 'mouse') held.current = true }}
        onPointerLeave={() => { held.current = false }}
        onPointerDown={(e) => { touched.current = true; e.currentTarget.setPointerCapture(e.pointerId); moveTo(e.clientX) }}
        onPointerMove={(e) => { if (e.buttons) moveTo(e.clientX) }}>
        <svg viewBox={`0 0 ${W} ${H}`} className="block h-[180px] w-full md:h-[240px]" preserveAspectRatio="none" aria-hidden="true">
          <defs>
            <clipPath id="ms-left"><rect x="0" y="0" width={x} height={H} /></clipPath>
            <clipPath id="ms-right"><rect x={x} y="0" width={W - x} height={H} /></clipPath>
          </defs>
          <g clipPath="url(#ms-left)" className="fill-[#7FA7E0] motion-safe:animate-[ms-grow_900ms_ease-out_both] origin-center">
            {MIX_BARS}
          </g>
          <g clipPath="url(#ms-right)" className="fill-brand motion-safe:animate-[ms-grow_900ms_ease-out_both] origin-center">
            {MASTER_BARS}
          </g>
          {[MID - CEIL * MID, MID + CEIL * MID].map((y) => (
            <line key={y} x1={x} x2={W} y1={y} y2={y} stroke="#BDF2D8" strokeWidth="1" strokeDasharray="6 6" vectorEffect="non-scaling-stroke" opacity="0.7" />
          ))}
          <line x1={x} x2={x} y1="0" y2={H} stroke="#EDEDED" strokeWidth="2" vectorEffect="non-scaling-stroke" />
        </svg>
        <div role="slider" tabIndex={0} aria-label={t('Compare the mix and the master')} aria-valuemin={0} aria-valuemax={100}
          aria-valuenow={Math.round(split * 100)} aria-valuetext={t('{n}% mix', { n: Math.round(split * 100) })}
          onKeyDown={(e) => {
            if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') touched.current = true
            if (e.key === 'ArrowLeft') setSplit((s) => Math.max(0.02, s - 0.05))
            if (e.key === 'ArrowRight') setSplit((s) => Math.min(0.98, s + 0.05))
          }}
          style={{ left: `${split * 100}%` }}
          className="absolute top-1/2 flex h-11 w-11 -translate-x-1/2 -translate-y-1/2 items-center justify-center rounded-full border-2 border-fg bg-ink text-fg shadow-[0_0_0_6px_rgba(7,16,12,0.6)] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand">
          <svg width="18" height="12" viewBox="0 0 18 12" aria-hidden="true"><path d="M6 1 1 6l5 5M12 1l5 5-5 5" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" /></svg>
        </div>
        <span className="pointer-events-none absolute left-3 top-2 bg-ink-800 px-1.5 text-sm font-medium text-[#A9C6EE]">{t('Your mix')}</span>
        <span className="pointer-events-none absolute right-3 top-2 bg-ink-800 px-1.5 text-sm font-medium text-brand">{t('Mastered')}</span>
      </div>
      <figcaption className="mt-3 flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1 text-xs text-fg-faint">
        <span>{t('Drag the handle. Illustration: the master raises the level and keeps the peaks under the dotted ceiling.')}</span>
        {auto && <span dir="ltr" aria-hidden="true" className="font-mono tabular-nums text-brand">{(MIX_LUFS + (1 - split) * (MASTER_LUFS - MIX_LUFS)).toFixed(1)} LUFS</span>}
      </figcaption>
    </figure>
  )
}
