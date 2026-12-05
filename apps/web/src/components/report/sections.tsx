import type { Finding, Report } from '@/lib/types'
import { cn, fmt } from '@/lib/utils'

export function Metric({ label, value, unit, note, warn }: { label: string; value: string; unit?: string; note?: string; warn?: boolean }) {
  return (
    <div className="card flex min-w-0 flex-col gap-1.5 p-4">
      <div className="label">{label}</div>
      <div className={cn('font-mono text-2xl', warn ? 'text-amber' : 'text-fg')}>
        {value}{unit && <span className="ml-1.5 text-xs text-fg-faint">{unit}</span>}
      </div>
      {note && <div className="text-xs text-fg-faint">{note}</div>}
    </div>
  )
}

export function MetricGrid({ r }: { r: Report }) {
  const tp = r.peaks.true_peak_dbtp
  return (
    <div className="grid grid-cols-2 gap-3 sm:grid-cols-3 xl:grid-cols-6">
      <Metric label="Integrated" value={fmt(r.loudness.integrated_lufs)} unit="LUFS" note={r.loudness.integrated_note ?? 'BS.1770-4, gated'} />
      <Metric label="True peak" value={fmt(tp, 2, true)} unit="dBTP" note={`${r.peaks.oversampling}x oversampled`} warn={tp !== null && tp > -1} />
      <Metric label="Loudness range" value={fmt(r.loudness.loudness_range_lu)} unit="LU" note="EBU Tech 3342" />
      <Metric label="PLR" value={fmt(r.dynamics.plr_db)} unit="dB" note="true peak − integrated" />
      <Metric label="RMS" value={fmt(r.levels.rms_dbfs)} unit="dBFS" note={`crest ${fmt(r.levels.crest_factor_db)} dB`} />
      <Metric label="Correlation" value={r.stereo ? fmt(r.stereo.correlation, 2) : 'mono'} note={r.stereo ? `mono change ${fmt(r.stereo.mono_fold_down_db, 2)} dB` : 'single channel'} />
    </div>
  )
}

const SEV: Record<Finding['severity'], string> = {
  high: 'bg-amber text-ink', medium: 'bg-[#E0B96A] text-ink', low: 'bg-ink-500 text-fg', info: 'bg-ink-600 text-fg-muted',
}

export function Findings({ findings }: { findings: Finding[] }) {
  if (findings.length === 0) {
    return <p className="text-sm text-fg-muted">No technical problems were measured with the current thresholds.</p>
  }
  return (
    <ul className="divide-y divide-ink-600">
      {findings.map((f, i) => (
        <li key={i} className="flex gap-3 py-3">
          <span className={cn('h-fit rounded px-2 py-0.5 text-[11px] font-semibold capitalize', SEV[f.severity])}>{f.severity}</span>
          <div className="min-w-0">
            <div className="text-sm font-semibold">{f.title}</div>
            <p className="mt-1 text-sm leading-relaxed text-fg-muted">{f.detail}</p>
            {f.measured !== undefined && (
              <div className="mt-1.5 font-mono text-xs text-amber-soft">
                measured {typeof f.measured === 'number' && !Number.isInteger(f.measured) ? fmt(f.measured, 2) : f.measured} {f.unit}
                {f.threshold !== undefined && ` · threshold ${fmt(f.threshold, 1)} ${f.unit ?? ''}`}
              </div>
            )}
            {f.times_seconds && f.times_seconds.length > 0 && (
              <div className="mt-1 font-mono text-xs text-fg-faint">at {f.times_seconds.slice(0, 6).map((t) => `${t.toFixed(2)} s`).join(', ')}</div>
            )}
          </div>
        </li>
      ))}
    </ul>
  )
}

const TONAL: Record<string, string> = {
  sub: 'Sub', bass: 'Bass', low_mid: 'Low mids', mid: 'Mids', high_mid: 'High mids', presence: 'Presence', air: 'Air',
}

export function TonalBalance({ r }: { r: Report }) {
  return (
    <div className="flex flex-col gap-2.5">
      {Object.entries(r.spectrum.tonal_balance).map(([k, v]) => {
        const w = v.share_db === null ? 0 : Math.max(2, ((40 + v.share_db) / 40) * 100)
        return (
          <div key={k} className="grid grid-cols-[150px_minmax(0,1fr)_70px] items-center gap-3 text-sm">
            <span className="text-fg-muted">{TONAL[k] ?? k} <span className="text-[11px] text-fg-faint">{v.range_hz[0]}–{v.range_hz[1] >= 1000 ? `${v.range_hz[1] / 1000}k` : v.range_hz[1]}</span></span>
            <div className="h-2 rounded bg-ink-600"><div className="h-2 rounded bg-amber/85" style={{ width: `${w}%` }} /></div>
            <span className="text-right font-mono">{fmt(v.share_db)} dB</span>
          </div>
        )
      })}
      <p className="mt-1 text-xs text-fg-faint">Share of the 20 Hz–20 kHz energy in each band. Spectral centroid {fmt(r.spectrum.spectral_centroid_hz, 0)} Hz.</p>
    </div>
  )
}

function Row({ k, v }: { k: string; v: string }) {
  return (<><dt className="text-fg-muted">{k}</dt><dd className="text-right font-mono">{v}</dd></>)
}

export function StereoAndLevels({ r }: { r: Report }) {
  const s = r.stereo
  const ch = r.peaks.true_peak_per_channel_dbtp
  return (
    <dl className="grid grid-cols-[minmax(0,1fr)_auto] gap-x-4 gap-y-2 text-sm">
      {s && <>
        <Row k="L/R correlation" v={fmt(s.correlation, 3)} />
        <Row k="Low-end correlation (<150 Hz)" v={fmt(s.low_band_correlation, 3)} />
        <Row k="Lowest 400 ms correlation" v={fmt(s.min_window_correlation, 3)} />
        <Row k="Out-of-phase share" v={s.negative_correlation_share === null ? '—' : `${fmt(s.negative_correlation_share * 100, 1)} %`} />
        <Row k="Side vs mid" v={`${fmt(s.side_to_mid_db)} dB`} />
        <Row k="L/R balance" v={`${fmt(s.balance_db, 2, true)} dB`} />
      </>}
      <Row k="Sample peak" v={`${fmt(r.peaks.sample_peak_dbfs, 2)} dBFS`} />
      <Row k={`True peak per channel`} v={ch.map((c) => fmt(c, 2)).join(' / ') + ' dBTP'} />
      <Row k="DC offset per channel" v={r.levels.dc_offset_dbfs.map((d) => fmt(d)).join(' / ') + ' dBFS'} />
      <Row k="Clipped runs" v={`${r.defects.clipping.event_count} (${r.defects.clipping.clipped_samples} samples)`} />
      <Row k="Leading / trailing silence" v={`${fmt(r.defects.silence.leading_seconds, 2)} / ${fmt(r.defects.silence.trailing_seconds, 2)} s`} />
    </dl>
  )
}
