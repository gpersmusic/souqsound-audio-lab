'use client'
import { useCallback, useEffect, useRef, useState } from 'react'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { cn } from '@/lib/utils'

/**
 * Home: a slider of before / after scenes, one problem and its fix each, starting with room calibration.
 * It plays by itself (the "after" comes in part-way through each scene) only while on screen, pauses on
 * hover or focus, and stops for good once the visitor uses a control. Reduced motion: no autoplay, "after" shown.
 * The values are an illustration, not a measurement.
 */
type Kind = 'room' | 'wave' | 'low' | 'high'
const SCENES: { kind: Kind; tag: string; module: string; problem: string; fix: string; text: string; view: string; stats: [string, string, string][] }[] = [
  { kind: 'room', tag: tk('New'), module: tk('Room calibration'), problem: tk('Your room is lying to you.'), fix: tk('Hear what is really there.'),
    text: tk('Measure your room with a microphone, find its resonances and listen through a correction that never touches your files.'), view: tk('Room response'),
    stats: [[tk('Strongest resonance'), '+9 dB · 63 Hz', '+1 dB · 63 Hz'], [tk('Spread from 40 to 300 Hz'), '±9 dB', '±2 dB']] },
  { kind: 'wave', tag: tk('Mastering'), module: tk('12 genre profiles'), problem: tk('Your mix sounds small.'), fix: tk('The master hits its target.'),
    text: tk('Pick one of 12 genre profiles and your loudness target. The Lab reaches it within 0.1 LU without going over your true-peak ceiling.'), view: tk('Waveform'),
    stats: [[tk('Integrated loudness'), '−19.6 LUFS', '−11.0 LUFS'], [tk('True peak'), '−4.8 dBTP', '−1.0 dBTP']] },
  { kind: 'low', tag: tk('Mix Doctor'), module: tk('Diagnosis'), problem: tk('The bass is boomy.'), fix: tk('It tightens up.'),
    text: tk('Mix Doctor finds the excess around 120 Hz and suggests an EQ and mono bass, which you compare A/B before a new file is created.'), view: tk('Spectrum'),
    stats: [[tk('80 to 160 Hz band'), '+4.2 dB', '+0.6 dB'], [tk('Mono bass'), '—', '< 150 Hz']] },
  { kind: 'high', tag: tk('Mix Doctor'), module: tk('De-esser'), problem: tk('The S sounds hiss.'), fix: tk('The voice stays smooth.'),
    text: tk('Sibilance between 6 and 8 kHz is found and tamed by a de-esser you can adjust, without dulling the air of the voice.'), view: tk('Spectrum'),
    stats: [[tk('6 to 8 kHz band'), '+5.1 dB', '+0.8 dB'], [tk('Max reduction'), '0 dB', '−4 dB']] },
]
const N = 56
const SCENE_MS = 7000
function seeded(i: number) {
  const x = Math.sin(i * 12.9898 + 78.233) * 43758.5453
  return x - Math.floor(x)
}
/** Bar heights (0 to 1) and whether each bar is the problem area. */
function bars(kind: Kind, after: boolean, s: number) {
  return Array.from({ length: N }, (_, j) => {
    const r = seeded(j + s * 50)
    if (kind === 'wave') {
      const v = 0.2 + 0.4 * r + (j % 6 === 0 ? 0.15 : 0)
      return { h: after ? Math.min(0.88, Math.tanh(v * 1.9)) : v * 0.55, hot: false }
    }
    if (kind === 'room') {
      const dev = (j < 20 ? Math.sin(j * 1.3) * 0.18 * (1 - j / 20) : 0) + (j === 6 ? 0.22 : 0)
      return { h: 0.5 + (after ? dev * 0.15 : dev) + r * 0.04, hot: j < 20 && Math.abs(dev) > 0.08 }
    }
    const [a, b] = kind === 'low' ? [4, 11] : [40, 46]
    const hot = j >= a && j <= b
    return { h: Math.max(0.08, 0.62 - j * 0.007 + 0.1 * r + (hot ? (after ? 0.03 : 0.26) : 0)), hot }
  })
}

export function BeforeAfter() {
  const { t, locale } = useI18n()
  const num = (s: string) => (locale === 'fr' ? s.replace(/(\d)\.(\d)/g, '$1,$2') : s)
  const [i, setI] = useState(0)
  const [elapsed, setElapsed] = useState(0)
  const [after, setAfter] = useState(false)
  const [stopped, setStopped] = useState(false) // the visitor took over
  const [reduced, setReduced] = useState(false)
  const held = useRef(false)
  const visible = useRef(false)
  const clock = useRef(0)
  const box = useRef<HTMLElement>(null)

  useEffect(() => {
    const mq = window.matchMedia('(prefers-reduced-motion: reduce)')
    const sync = () => { setReduced(mq.matches); if (mq.matches) setAfter(true) }
    sync()
    mq.addEventListener('change', sync)
    const io = new IntersectionObserver(([e]) => { visible.current = e.isIntersecting })
    if (box.current) io.observe(box.current)
    return () => { mq.removeEventListener('change', sync); io.disconnect() }
  }, [])

  useEffect(() => {
    if (stopped || reduced) return
    const id = window.setInterval(() => {
      if (held.current || !visible.current || document.hidden) return
      clock.current += 100
      if (clock.current >= SCENE_MS) { clock.current = 0; setI((k) => (k + 1) % SCENES.length); setAfter(false) }
      else setAfter(clock.current > SCENE_MS * 0.4)
      setElapsed(clock.current)
    }, 100)
    return () => window.clearInterval(id)
  }, [stopped, reduced])

  const go = useCallback((k: number) => { clock.current = 0; setI((k + SCENES.length) % SCENES.length); setElapsed(0); setAfter(reduced); setStopped(true) }, [reduced])
  const s = SCENES[i]
  const running = !stopped && !reduced
  const shape = bars(s.kind, after, i)

  return (
    <section ref={box} aria-roledescription={t('carousel')} aria-label={t('Before and after')}
      onPointerEnter={(e) => { if (e.pointerType === 'mouse') held.current = true }} onPointerLeave={() => { held.current = false }}
      onFocus={() => { held.current = true }} onBlur={() => { held.current = false }}
      className="mx-auto max-w-[1180px] px-5 py-20">
      <p className="label">{t('Before and after')}</p>
      <div className="mt-6 grid items-center gap-10 md:grid-cols-2 md:gap-12">
        <div aria-live={running ? 'off' : 'polite'} className="min-w-0">
          <span className="inline-flex items-center gap-2 rounded-full border border-white/10 bg-white/5 py-1 pe-3 ps-1 text-xs text-fg-muted">
            <span className="rounded-full bg-brand px-2 py-0.5 font-semibold text-ink">{t(s.tag)}</span>{t(s.module)}
          </span>
          <h2 className="mt-5 font-serif text-4xl leading-[1.02] tracking-[-0.02em] md:text-6xl">
            {t(s.problem)}<br /><em className="rolling-word text-brand">{t(s.fix)}</em>
          </h2>
          <p className="mt-5 max-w-md leading-relaxed text-fg-muted">{t(s.text)}</p>
        </div>

        <div className="min-w-0 rounded-[22px] bg-[linear-gradient(135deg,#1FA971_0%,#0C3B2A_45%,#16825A_100%)] p-[1px] shadow-[0_40px_120px_-30px_rgba(31,169,113,0.45)]">
          <div className="rounded-[21px] bg-ink-800 p-4 md:p-5">
            <div className="flex flex-wrap items-center justify-between gap-3">
              <span className="text-sm font-medium">{t(s.view)}</span>
              <div role="group" aria-label={t('Before and after')} className="flex rounded-full border border-ink-500 p-1 text-sm">
                {([false, true] as const).map((a) => (
                  <button key={String(a)} type="button" aria-pressed={after === a} onClick={() => { setAfter(a); setStopped(true) }}
                    className={cn('min-h-[34px] rounded-full px-4 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand',
                      after === a ? (a ? 'bg-brand font-semibold text-ink' : 'bg-fg font-semibold text-ink') : 'text-fg-muted hover:text-fg')}>
                    {a ? t('After') : t('Before')}
                  </button>
                ))}
              </div>
            </div>
            <div dir="ltr" aria-hidden="true" className={cn('mt-4 flex h-[220px] gap-[3px] rounded-xl border border-ink-600 bg-ink p-3', s.kind === 'wave' ? 'items-center' : 'items-end')}>
              {shape.map((b, j) => (
                <i key={j} className={cn('flex-1 rounded-sm transition-[height,background-color] duration-700 ease-[cubic-bezier(0.2,0.8,0.2,1)] motion-reduce:transition-none',
                  s.kind === 'wave' || s.kind === 'room' ? (after ? 'bg-brand' : 'bg-[#7FA7E0]') : b.hot ? (after ? 'bg-brand' : 'bg-warn') : 'bg-[#2E7D5E]')}
                  style={{ height: `${b.h * 100}%` }} />
              ))}
            </div>
            <div dir="ltr" aria-hidden="true" className="mt-2 flex justify-between font-mono text-[11px] text-fg-faint">
              {(s.kind === 'wave' ? ['0:00', '1:00', '2:00', '3:00'] : ['20 Hz', '200 Hz', '2 kHz', '20 kHz']).map((x) => <span key={x}>{x}</span>)}
            </div>
            <dl className="mt-4 grid grid-cols-2 gap-3">
              {s.stats.map(([k, a, b]) => (
                <div key={k} className="rounded-xl border border-ink-600 px-3 py-2.5">
                  <dt className="text-xs text-fg-faint">{t(k)}</dt>
                  <dd className={cn('mt-1 font-display text-lg font-semibold tabular-nums transition-colors duration-500', after ? 'text-brand' : 'text-warn')}>
                    <span dir="ltr" className="inline-block">{num(after ? b : a)}</span>
                  </dd>
                </div>
              ))}
            </dl>
            <p className="mt-3 text-xs text-fg-faint">{t('Illustration: the values show the kind of change, not a measurement of your file.')}</p>
          </div>
        </div>
      </div>

      <div className="mt-10 flex flex-wrap items-center gap-3">
        <button type="button" onClick={() => go(i - 1)} aria-label={t('Previous scene')}
          className="flex h-11 w-11 items-center justify-center rounded-full border border-ink-500 hover:bg-white/5 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand">
          <svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true" className="rtl:rotate-180"><path d="M10 3 5 8l5 5" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" /></svg>
        </button>
        <button type="button" onClick={() => go(i + 1)} aria-label={t('Next scene')}
          className="flex h-11 w-11 items-center justify-center rounded-full border border-ink-500 hover:bg-white/5 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand">
          <svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true" className="rtl:rotate-180"><path d="m6 3 5 5-5 5" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" /></svg>
        </button>
        <div className="order-last grid w-full grid-cols-4 gap-2 sm:order-none sm:w-auto sm:flex-1">
          {SCENES.map((x, k) => (
            <button key={x.problem} type="button" onClick={() => go(k)} aria-current={k === i ? 'true' : undefined}
              className={cn('relative min-h-[44px] pt-3.5 text-start text-xs focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand sm:text-sm', k === i ? 'text-fg' : 'text-fg-faint hover:text-fg-muted')}>
              <span aria-hidden="true" className="absolute inset-x-0 top-0 h-[3px] rounded-full bg-ink-600" />
              <span aria-hidden="true" className="absolute start-0 top-0 h-[3px] rounded-full bg-brand"
                style={{ width: `${k < i ? 100 : k > i ? 0 : running ? (elapsed / SCENE_MS) * 100 : 100}%` }} />
              {t(x.module)}
            </button>
          ))}
        </div>
        {!reduced && (
          <button type="button" onClick={() => { setStopped((v) => !v); clock.current = 0; setElapsed(0) }}
            className="min-h-[44px] rounded-full border border-ink-500 px-4 text-sm text-fg-muted hover:text-fg focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand">
            {stopped ? t('Play') : t('Pause')}
          </button>
        )}
      </div>
    </section>
  )
}
