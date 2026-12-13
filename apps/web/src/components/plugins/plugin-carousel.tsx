'use client'
import { ChevronLeft, ChevronRight, ArrowDown } from 'lucide-react'
import { useEffect, useState } from 'react'
import { useT } from '@/lib/i18n/client'
import { PLUGIN_IDS, PLUGIN_INFO, type PluginId } from '@/lib/plugins'
import { cn } from '@/lib/utils'
import { PluginArt } from './plugin-art'

/**
 * The plugins as a row of cover cards: the one in front is large, its neighbours step back and fade.
 * Arrows, the side cards and the keyboard turn the row; it also turns by itself until someone touches it.
 */
export function PluginCarousel({ onOpen }: { onOpen: (id: PluginId) => void }) {
  const t = useT()
  const [at, setAt] = useState(0)
  const [auto, setAuto] = useState(true)
  const n = PLUGIN_IDS.length
  const go = (d: number) => { setAuto(false); setAt((i) => (i + d + n) % n) }

  useEffect(() => {
    if (!auto || window.matchMedia('(prefers-reduced-motion: reduce)').matches) return
    const h = window.setInterval(() => setAt((i) => (i + 1) % n), 4500)
    return () => window.clearInterval(h)
  }, [auto, n])

  return (
    <div className="relative" onKeyDown={(e) => { if (e.key === 'ArrowLeft') go(-1); if (e.key === 'ArrowRight') go(1) }}>
      <div dir="ltr" className="relative mx-auto h-[380px] max-w-[980px] [perspective:1400px] sm:h-[440px]" aria-roledescription={t('carousel')}>
        {PLUGIN_IDS.map((id, i) => {
          // signed distance from the front card, wrapped so the row loops
          let d = i - at
          if (d > n / 2) d -= n
          if (d < -n / 2) d += n
          const front = d === 0
          const info = PLUGIN_INFO[id]
          return (
            <div key={id}
              className={cn('absolute left-1/2 top-0 h-[360px] w-[264px] transition-all duration-500 ease-out sm:h-[420px] sm:w-[310px]',
                front ? 'z-30' : Math.abs(d) === 1 ? 'z-20' : 'z-10')}
              style={{
                transform: `translateX(calc(-50% + ${d * 62}%)) scale(${front ? 1 : Math.abs(d) === 1 ? 0.82 : 0.68}) rotateY(${d * -8}deg)`,
                opacity: front ? 1 : Math.abs(d) === 1 ? 0.75 : Math.abs(d) === 2 ? 0.35 : 0,
                pointerEvents: Math.abs(d) > 2 ? 'none' : undefined,
              }}>
              <button type="button" onClick={() => (front ? onOpen(id) : go(d))} aria-label={front ? t('See {name}', { name: info.name }) : info.name}
                className={cn('group relative block h-full w-full overflow-hidden rounded-[28px] border text-start shadow-2xl transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand',
                  front ? 'border-white/20 shadow-black/60' : 'border-white/10 shadow-black/40')}>
                <PluginArt id={id} className="transition-transform duration-700 group-hover:scale-[1.03]" />
                <div className={cn('absolute inset-x-0 bottom-0 flex items-end justify-between gap-3 p-6 transition-opacity', front ? 'opacity-100' : 'opacity-0')}>
                  <div>
                    <div className="text-xs font-semibold uppercase tracking-[0.18em] text-white/70">{t(info.tagline)}</div>
                    <div className="mt-1 font-display text-2xl font-semibold text-white">{info.short}</div>
                  </div>
                  <span className="grid h-12 w-12 shrink-0 place-items-center rounded-full border border-white/25 bg-white/10 text-white backdrop-blur-md transition-colors group-hover:bg-white/20">
                    <ArrowDown size={20} aria-hidden="true" />
                  </span>
                </div>
              </button>
            </div>
          )
        })}
      </div>
      <div className="mt-6 flex items-center justify-center gap-4">
        <button type="button" onClick={() => go(-1)} aria-label={t('Previous plugin')} className="grid h-10 w-10 place-items-center rounded-full border border-white/15 text-fg-muted hover:bg-white/5 hover:text-fg rtl:rotate-180">
          <ChevronLeft size={18} aria-hidden="true" />
        </button>
        <div className="flex gap-2" role="group" aria-label={t('Plugins')}>
          {PLUGIN_IDS.map((id, i) => (
            <button key={id} type="button" onClick={() => { setAuto(false); setAt(i) }} aria-label={PLUGIN_INFO[id].name} aria-current={i === at}
              className={cn('h-2 rounded-full transition-all', i === at ? 'w-7 bg-brand' : 'w-2 bg-white/25 hover:bg-white/40')} />
          ))}
        </div>
        <button type="button" onClick={() => go(1)} aria-label={t('Next plugin')} className="grid h-10 w-10 place-items-center rounded-full border border-white/15 text-fg-muted hover:bg-white/5 hover:text-fg rtl:rotate-180">
          <ChevronRight size={18} aria-hidden="true" />
        </button>
      </div>
    </div>
  )
}
