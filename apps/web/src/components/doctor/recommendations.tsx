'use client'
import { api } from '@/lib/api'
import type { Recommendation, Severity } from '@/lib/types'
import { cn, fmt } from '@/lib/utils'

const SEV: Record<Severity, string> = {
  high: 'bg-amber text-ink', medium: 'bg-[#E0B96A] text-ink', low: 'bg-ink-500 text-fg', info: 'bg-ink-600 text-fg-muted',
}

const MODULE_NAMES: Record<string, string> = {
  peaking_eq: 'Bell EQ', low_shelf: 'Low shelf', high_shelf: 'High shelf', highpass: 'High-pass', lowpass: 'Low-pass',
  deesser: 'De-esser', bass_mono: 'Mono bass', dc_remove: 'DC removal', compressor: 'Compressor', limiter: 'Limiter',
  gain: 'Gain', stereo_width: 'Stereo width',
}

export function describeCorrection(c: { type: string; params: Record<string, number> }): string {
  const p = c.params
  const f = (v: number) => (v >= 1000 ? `${fmt(v / 1000, v % 1000 ? 1 : 0)} kHz` : `${fmt(v, 0)} Hz`)
  switch (c.type) {
    case 'peaking_eq': return `Bell EQ ${fmt(p.gain_db, 1, true)} dB at ${f(p.freq_hz)}, Q ${fmt(p.q, 1)}`
    case 'low_shelf': case 'high_shelf': return `${MODULE_NAMES[c.type]} ${fmt(p.gain_db, 1, true)} dB at ${f(p.freq_hz)}`
    case 'highpass': return `High-pass at ${f(p.freq_hz)}, ${p.order * 6} dB/oct`
    case 'deesser': return `De-esser from ${f(p.freq_hz)}, threshold ${fmt(p.threshold_db, 1)} dBFS, max ${fmt(p.max_reduction_db, 0)} dB`
    case 'bass_mono': return `Mono below ${f(p.freq_hz)}`
    case 'dc_remove': return 'DC offset removal'
    default: return MODULE_NAMES[c.type] ?? c.type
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
  if (recs.length === 0) {
    return <p className="text-sm text-fg-muted">Mix Doctor found nothing to correct with the current thresholds.</p>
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
              <input type="checkbox" aria-label={`Use the correction for ${r.details?.title ?? r.issue_type}`}
                className="mt-1 h-4 w-4 accent-amber" disabled={!r.suggested_correction || dismissed}
                checked={!!selected?.has(r.id)} onChange={() => onToggle(r.id)} />
            )}
            <span className={cn('h-fit rounded px-2 py-0.5 text-[11px] font-semibold capitalize', SEV[r.severity])}>{r.severity}</span>
            <div className="min-w-0 flex-1">
              <div className="flex flex-wrap items-baseline justify-between gap-2">
                <div className="text-sm font-semibold">{r.details?.title ?? r.issue_type}</div>
                {onStatus && (
                  <button className="text-xs text-fg-faint hover:text-amber" onClick={() => void setStatus(r.id, dismissed ? 'open' : 'dismissed')}>
                    {dismissed ? 'Restore' : 'Dismiss'}
                  </button>
                )}
              </div>
              <p className="mt-1 text-sm leading-relaxed text-fg-muted">{r.explanation}</p>
              {r.recommendation && <p className="mt-1 text-sm leading-relaxed">{r.recommendation}</p>}
              <div className="mt-1.5 font-mono text-xs text-amber-soft">
                {r.measured_value !== null && <>measured {fmt(r.measured_value, 2)} {r.unit}</>}
                {r.threshold_value !== null && <> · threshold {fmt(r.threshold_value, 1)} {r.unit}</>}
              </div>
              {r.suggested_correction
                ? <div className="mt-1 font-mono text-xs text-fg">→ {describeCorrection(r.suggested_correction)}</div>
                : <div className="mt-1 text-xs text-fg-faint">No automatic correction: this has to be fixed in the mix session.</div>}
              {r.details?.times_seconds && r.details.times_seconds.length > 0 && (
                <div className="mt-1 font-mono text-xs text-fg-faint">at {r.details.times_seconds.slice(0, 6).map((t) => `${t.toFixed(2)} s`).join(', ')}</div>
              )}
            </div>
          </li>
        )
      })}
    </ul>
  )
}
