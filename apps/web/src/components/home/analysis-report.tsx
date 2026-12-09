'use client'
import { useEffect, useRef, useState } from 'react'
import { useI18n } from '@/lib/i18n/client'
import { cn } from '@/lib/utils'

/**
 * Home: a sample analysis report, drawn from fixed values (an illustration, not a measurement).
 * The spectrum grows in once, when it scrolls into view; reduced motion shows it straight away.
 */
const N = 56
function seeded(i: number) {
  const x = Math.sin(i * 12.9898 + 78.233) * 43758.5453
  return x - Math.floor(x)
}
// a falling spectrum with two bumps that Mix Doctor flags: low end near 120 Hz, sibilance near 7 kHz
const LOW = [6, 11]
const HIGH = [42, 46]
const BANDS = Array.from({ length: N }, (_, i) => {
  const flagged = (i >= LOW[0] && i <= LOW[1]) || (i >= HIGH[0] && i <= HIGH[1])
  const h = Math.min(0.96, Math.max(0.1, 0.78 - i * 0.008 + 0.1 * seeded(i) + (flagged ? 0.2 : 0)))
  return { h, flagged }
})

export function AnalysisReport() {
  const { t, locale } = useI18n()
  const num = (v: string) => (locale === 'fr' ? v.replace('.', ',') : v)
  const box = useRef<HTMLDivElement>(null)
  const [shown, setShown] = useState(false)

  useEffect(() => {
    const el = box.current
    if (!el) return
    const io = new IntersectionObserver(([e]) => { if (e.isIntersecting) { setShown(true); io.disconnect() } }, { threshold: 0.3 })
    io.observe(el)
    return () => io.disconnect()
  }, [])

  const metrics: [string, string, string][] = [
    [t('Integrated loudness'), '−14.2', 'LUFS'],
    [t('True peak'), '−1.0', 'dBTP'],
    [t('Loudness range'), '6.1', 'LU'],
    [t('L/R correlation'), '0.82', ''],
  ]
  const at = (i: number) => `${(i / N) * 100}%`

  return (
    <div ref={box} className="overflow-hidden rounded-[21px] border border-ink-600 bg-ink-800 text-start">
      <div className="flex items-center gap-3 border-b border-ink-600 px-4 py-3">
        <span aria-hidden="true" className="flex gap-1.5"><i className="h-3 w-3 rounded-full bg-[#FF5F57]" /><i className="h-3 w-3 rounded-full bg-[#FEBC2E]" /><i className="h-3 w-3 rounded-full bg-[#28C840]" /></span>
        <span className="text-sm font-medium">{t('Analysis report')}</span>
        <span dir="ltr" className="ms-auto hidden truncate font-mono text-xs text-fg-faint sm:inline">mix_v3.wav · 3:24 · 48 kHz</span>
      </div>
      <div className="grid gap-4 p-4 md:grid-cols-[minmax(0,1fr)_minmax(0,2fr)] md:p-6">
        <dl className="grid grid-cols-2 gap-3">
          {metrics.map(([label, value, unit], i) => (
            <div key={label} className={cn('rounded-xl border border-ink-600 bg-ink p-3.5 transition duration-700 motion-reduce:transition-none',
              shown ? 'translate-y-0 opacity-100' : 'translate-y-3 opacity-0 motion-reduce:translate-y-0 motion-reduce:opacity-100')}
              style={{ transitionDelay: `${i * 90}ms` }}>
              <dt className="text-xs text-fg-faint">{label}</dt>
              <dd className="mt-1.5 font-display text-2xl font-semibold tabular-nums">
                <span dir="ltr" className="inline-block">{num(value)}{unit && <span className="ms-1 text-sm font-medium text-fg-muted">{unit}</span>}</span>
              </dd>
            </div>
          ))}
        </dl>
        <figure className="flex min-w-0 flex-col rounded-xl border border-ink-600 bg-ink p-3.5">
          <figcaption className="text-xs text-fg-faint">{t('Spectrum')}</figcaption>
          {/* frequencies run left to right in every language, like the studio's own charts */}
          <div dir="ltr" className="relative mt-3 h-[190px]">
            <div aria-hidden="true" className="absolute inset-0 flex items-end gap-[3px]">
              {BANDS.map((b, i) => (
                <i key={i} className={cn('flex-1 origin-bottom rounded-sm transition-transform duration-700 ease-out motion-reduce:transition-none',
                  b.flagged ? 'bg-warn' : 'bg-[#2E7D5E]', shown ? 'scale-y-100' : 'scale-y-0 motion-reduce:scale-y-100')}
                  style={{ height: `${b.h * 100}%`, transitionDelay: `${i * 12}ms` }} />
              ))}
            </div>
            <span className={cn('absolute top-0 whitespace-nowrap rounded-md bg-warn px-2 py-1 text-[11px] sm:text-xs font-semibold text-ink transition-opacity delay-700 duration-500 motion-reduce:transition-none', shown ? 'opacity-100' : 'opacity-0 motion-reduce:opacity-100')}
              style={{ left: at(LOW[0]) }}><bdi>{t('Boomy bass')}</bdi> · 120 Hz</span>
            <span className={cn('absolute top-12 whitespace-nowrap rounded-md bg-warn px-2 py-1 text-[11px] sm:text-xs font-semibold text-ink transition-opacity delay-1000 duration-500 motion-reduce:transition-none', shown ? 'opacity-100' : 'opacity-0 motion-reduce:opacity-100')}
              style={{ right: `${100 - ((HIGH[1] + 1) / N) * 100}%` }}><bdi>{t('Harsh sibilance')}</bdi> · 7 kHz</span>
          </div>
          <div dir="ltr" aria-hidden="true" className="mt-2 flex justify-between font-mono text-[11px] text-fg-faint"><span>20 Hz</span><span>200 Hz</span><span>2 kHz</span><span>20 kHz</span></div>
        </figure>
      </div>
      <p className="border-t border-ink-600 px-4 py-3 text-xs text-fg-faint md:px-6">
        {t('Illustration of a report. In the Lab every value is measured on your file, following ITU-R BS.1770 and EBU R128.')}
      </p>
    </div>
  )
}
