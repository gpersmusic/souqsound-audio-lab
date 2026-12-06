'use client'
import { useT } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import type { Finding, Report } from '@/lib/types'
import { cn, fmt } from '@/lib/utils'

export function Metric({ label, value, unit, note, warn }: { label: string; value: string; unit?: string; note?: string; warn?: boolean }) {
  return (
    <div className="card flex min-w-0 flex-col gap-1.5 p-4">
      <div className="label">{label}</div>
      <div dir="ltr" className={cn('font-mono text-2xl rtl:text-right', warn ? 'text-warn' : 'text-fg')}>
        {value}{unit && <span className="ml-1.5 text-xs text-fg-faint">{unit}</span>}
      </div>
      {note && <div className="text-xs text-fg-faint">{note}</div>}
    </div>
  )
}

export function MetricGrid({ r }: { r: Report }) {
  const t = useT()
  const tp = r.peaks.true_peak_dbtp
  return (
    <div className="grid grid-cols-2 gap-3 sm:grid-cols-3 xl:grid-cols-6">
      <Metric label={t('Integrated')} value={fmt(r.loudness.integrated_lufs)} unit="LUFS" note={r.loudness.integrated_note ?? t('BS.1770-4, gated')} />
      <Metric label={t('True peak')} value={fmt(tp, 2, true)} unit="dBTP" note={t('{n}x oversampled', { n: r.peaks.oversampling })} warn={tp !== null && tp > -1} />
      <Metric label={t('Loudness range')} value={fmt(r.loudness.loudness_range_lu)} unit="LU" note="EBU Tech 3342" />
      <Metric label="PLR" value={fmt(r.dynamics.plr_db)} unit="dB" note={t('true peak − integrated')} />
      <Metric label="RMS" value={fmt(r.levels.rms_dbfs)} unit="dBFS" note={t('crest {n} dB', { n: fmt(r.levels.crest_factor_db) })} />
      <Metric label={t('Correlation')} value={r.stereo ? fmt(r.stereo.correlation, 2) : 'mono'} note={r.stereo ? t('mono change {n} dB', { n: fmt(r.stereo.mono_fold_down_db, 2) }) : t('single channel')} />
    </div>
  )
}

const SEV: Record<Finding['severity'], string> = {
  high: 'bg-warn text-ink', medium: 'bg-[#E0B96A] text-ink', low: 'bg-ink-500 text-fg', info: 'bg-ink-600 text-fg-muted',
}

export function Findings({ findings }: { findings: Finding[] }) {
  const t = useT()
  if (findings.length === 0) {
    return <p className="text-sm text-fg-muted">{t('No technical problems were measured with the current thresholds.')}</p>
  }
  return (
    <ul className="divide-y divide-ink-600">
      {findings.map((f, i) => (
        <li key={i} className="flex gap-3 py-3">
          <span className={cn('h-fit rounded px-2 py-0.5 text-[11px] font-semibold capitalize', SEV[f.severity])}>{t(f.severity)}</span>
          <div className="min-w-0">
            <div className="text-sm font-semibold">{f.title}</div>
            <p className="mt-1 text-sm leading-relaxed text-fg-muted">{f.detail}</p>
            {f.measured !== undefined && (
              <div className="mt-1.5 text-xs text-brand-soft">
                {t('measured')} <span className="font-mono">{typeof f.measured === 'number' && !Number.isInteger(f.measured) ? fmt(f.measured, 2) : f.measured} {f.unit}</span>
                {f.threshold !== undefined && <> · {t('threshold')} <span className="font-mono">{fmt(f.threshold, 1)} {f.unit ?? ''}</span></>}
              </div>
            )}
            {f.times_seconds && f.times_seconds.length > 0 && (
              <div className="mt-1 text-xs text-fg-faint">{t('at')} <span className="font-mono">{f.times_seconds.slice(0, 6).map((x) => `${x.toFixed(2)} s`).join(', ')}</span></div>
            )}
          </div>
        </li>
      ))}
    </ul>
  )
}

const TONAL: Record<string, string> = {
  sub: tk('Sub'), bass: tk('Bass'), low_mid: tk('Low mids'), mid: tk('Mids'), high_mid: tk('High mids'), presence: tk('Presence'), air: tk('Air'),
}

export function TonalBalance({ r }: { r: Report }) {
  const t = useT()
  return (
    <div className="flex flex-col gap-2.5">
      {Object.entries(r.spectrum.tonal_balance).map(([k, v]) => {
        const w = v.share_db === null ? 0 : Math.max(2, ((40 + v.share_db) / 40) * 100)
        return (
          <div key={k} className="grid grid-cols-[150px_minmax(0,1fr)_70px] items-center gap-3 text-sm">
            <span className="text-fg-muted">{t(TONAL[k] ?? k)} <span dir="ltr" className="text-[11px] text-fg-faint">{v.range_hz[0]}–{v.range_hz[1] >= 1000 ? `${v.range_hz[1] / 1000}k` : v.range_hz[1]}</span></span>
            <div className="h-2 rounded bg-ink-600"><div className="h-2 rounded bg-brand/85" style={{ width: `${w}%` }} /></div>
            <span className="text-end font-mono">{fmt(v.share_db)} dB</span>
          </div>
        )
      })}
      <p className="mt-1 text-xs text-fg-faint">{t('Share of the 20 Hz–20 kHz energy in each band. Spectral centroid {n} Hz.', { n: fmt(r.spectrum.spectral_centroid_hz, 0) })}</p>
    </div>
  )
}

function Row({ k, v }: { k: string; v: string }) {
  return (<><dt className="text-fg-muted">{k}</dt><dd className="text-end font-mono">{v}</dd></>)
}

export function StereoAndLevels({ r }: { r: Report }) {
  const t = useT()
  const s = r.stereo
  const ch = r.peaks.true_peak_per_channel_dbtp
  return (
    <dl className="grid grid-cols-[minmax(0,1fr)_auto] gap-x-4 gap-y-2 text-sm">
      {s && <>
        <Row k={t('L/R correlation')} v={fmt(s.correlation, 3)} />
        <Row k={t('Low-end correlation (<150 Hz)')} v={fmt(s.low_band_correlation, 3)} />
        <Row k={t('Lowest 400 ms correlation')} v={fmt(s.min_window_correlation, 3)} />
        <Row k={t('Out-of-phase share')} v={s.negative_correlation_share === null ? '—' : `${fmt(s.negative_correlation_share * 100, 1)} %`} />
        <Row k={t('Side vs mid')} v={`${fmt(s.side_to_mid_db)} dB`} />
        <Row k={t('L/R balance')} v={`${fmt(s.balance_db, 2, true)} dB`} />
      </>}
      <Row k={t('Sample peak')} v={`${fmt(r.peaks.sample_peak_dbfs, 2)} dBFS`} />
      <Row k={t('True peak per channel')} v={ch.map((c) => fmt(c, 2)).join(' / ') + ' dBTP'} />
      <Row k={t('DC offset per channel')} v={r.levels.dc_offset_dbfs.map((d) => fmt(d)).join(' / ') + ' dBFS'} />
      <Row k={t('Clipped runs')} v={`${r.defects.clipping.event_count} (${t('{n} samples', { n: r.defects.clipping.clipped_samples })})`} />
      <Row k={t('Leading / trailing silence')} v={`${fmt(r.defects.silence.leading_seconds, 2)} / ${fmt(r.defects.silence.trailing_seconds, 2)} s`} />
    </dl>
  )
}
