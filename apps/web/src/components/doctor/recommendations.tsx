'use client'
import { api } from '@/lib/api'
import type { Recommendation, Severity } from '@/lib/types'
import { useT } from '@/lib/i18n/client'
import { tk, type T } from '@/lib/i18n/translate'
import { cn, fmt } from '@/lib/utils'

const SEV: Record<Severity, string> = {
  high: 'bg-warn text-ink', medium: 'bg-[#E0B96A] text-ink', low: 'bg-ink-500 text-fg', info: 'bg-ink-600 text-fg-muted',
}

const MODULE_NAMES: Record<string, string> = {
  peaking_eq: tk('Bell EQ'), low_shelf: tk('Low shelf'), high_shelf: tk('High shelf'), highpass: tk('High-pass'), lowpass: tk('Low-pass'),
  deesser: tk('De-esser'), bass_mono: tk('Mono bass'), dc_remove: tk('DC removal'), compressor: tk('Compressor'), limiter: tk('Limiter'),
  gain: tk('Gain'), stereo_width: tk('Stereo width'),
}

export function describeCorrection(c: { type: string; params: Record<string, number> }, t: T): string {
  const p = c.params
  const f = (v: number) => (v >= 1000 ? `${fmt(v / 1000, v % 1000 ? 1 : 0)} kHz` : `${fmt(v, 0)} Hz`)
  switch (c.type) {
    case 'peaking_eq': return t('Bell EQ {gain} dB at {f}, Q {q}', { gain: fmt(p.gain_db, 1, true), f: f(p.freq_hz), q: fmt(p.q, 1) })
    case 'low_shelf': case 'high_shelf': return t('{module} {gain} dB at {f}', { module: t(MODULE_NAMES[c.type]), gain: fmt(p.gain_db, 1, true), f: f(p.freq_hz) })
    case 'highpass': return t('High-pass at {f}, {slope} dB/oct', { f: f(p.freq_hz), slope: p.order * 6 })
    case 'deesser': return t('De-esser from {f}, threshold {th} dBFS, max {max} dB', { f: f(p.freq_hz), th: fmt(p.threshold_db, 1), max: fmt(p.max_reduction_db, 0) })
    case 'bass_mono': return t('Mono below {f}', { f: f(p.freq_hz) })
    case 'dc_remove': return t('DC offset removal')
    default: return MODULE_NAMES[c.type] ? t(MODULE_NAMES[c.type]) : c.type
  }
}

export function RecommendationList({
  recs, selected, onToggle, onStatus,
}: {
  recs: Recommendation[]
  selected?: Set<string>
  onToggle?: (id: string) => void
  onStatus?: (id: string, status: Recommendation['status']) => void
}) {
  const t = useT()
  if (recs.length === 0) {
    return <p className="text-sm text-fg-muted">{t('Mix Doctor found nothing to correct with the current thresholds.')}</p>
  }
  async function setStatus(id: string, status: Recommendation['status']) {
    await api(`/v1/recommendations/${id}`, { method: 'PATCH', body: JSON.stringify({ status }) })
    onStatus?.(id, status)
  }
  return (
    <ul className="divide-y divide-ink-600">
      {recs.map((r) => {
        const dismissed = r.status === 'dismissed'
        return (
          <li key={r.id} className={cn('flex gap-3 py-3', dismissed && 'opacity-50')}>
            {onToggle && (
              <input type="checkbox" aria-label={t('Use the correction for {issue}', { issue: r.details?.title ?? r.issue_type })}
                className="mt-1 h-4 w-4 accent-brand" disabled={!r.suggested_correction || dismissed}
                checked={!!selected?.has(r.id)} onChange={() => onToggle(r.id)} />
            )}
            <span className={cn('h-fit rounded px-2 py-0.5 text-[11px] font-semibold capitalize', SEV[r.severity])}>{t(r.severity)}</span>
            <div className="min-w-0 flex-1">
              <div className="flex flex-wrap items-baseline justify-between gap-2">
                <div className="text-sm font-semibold">{r.details?.title ?? r.issue_type}</div>
                {onStatus && (
                  <button className="text-xs text-fg-faint hover:text-brand" onClick={() => void setStatus(r.id, dismissed ? 'open' : 'dismissed')}>
                    {dismissed ? t('Restore') : t('Dismiss')}
                  </button>
                )}
              </div>
              <p className="mt-1 text-sm leading-relaxed text-fg-muted">{r.explanation}</p>
              {r.recommendation && <p className="mt-1 text-sm leading-relaxed">{r.recommendation}</p>}
              <div className="mt-1.5 text-xs text-brand-soft">
                {r.measured_value !== null && <>{t('measured')} <span className="font-mono">{fmt(r.measured_value, 2)} {r.unit}</span></>}
                {r.threshold_value !== null && <> · {t('threshold')} <span className="font-mono">{fmt(r.threshold_value, 1)} {r.unit}</span></>}
              </div>
              {r.suggested_correction
                ? <div className="mt-1 text-xs text-fg"><span className="rtl:hidden">→</span><span className="ltr:hidden">←</span> {describeCorrection(r.suggested_correction, t)}</div>
                : <div className="mt-1 text-xs text-fg-faint">{t('No automatic correction: this has to be fixed in the mix session.')}</div>}
              {r.details?.times_seconds && r.details.times_seconds.length > 0 && (
                <div className="mt-1 text-xs text-fg-faint">{t('at')} <span className="font-mono">{r.details.times_seconds.slice(0, 6).map((x) => `${x.toFixed(2)} s`).join(', ')}</span></div>
              )}
            </div>
          </li>
        )
      })}
    </ul>
  )
}
