'use client'
import {
  Area, AreaChart, CartesianGrid, Legend, Line, LineChart, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis,
} from 'recharts'
import type { Report } from '@/lib/types'
import { useT } from '@/lib/i18n/client'
import { fmt, fmtDuration } from '@/lib/utils'

const AXIS = { stroke: '#2E4038', tick: { fill: '#8E8E96', fontSize: 11 } }
const TIP = { contentStyle: { background: '#0E1713', border: '1px solid #2E4038', borderRadius: 8, fontSize: 12 }, labelStyle: { color: '#A8A8B0' } }

function decimate<T>(xs: T[], max = 1500): T[] {
  if (xs.length <= max) return xs
  const step = Math.ceil(xs.length / max)
  return xs.filter((_, i) => i % step === 0)
}

export function LoudnessChart({ report }: { report: Report }) {
  const t = useT()
  const ts = report.timeseries
  const n = Math.max(ts.momentary_lufs.length, ts.short_term_lufs.length)
  const rows = decimate(Array.from({ length: n }, (_, i) => {
    const t = ts.momentary_lufs_start_seconds + i * ts.hop_seconds
    const si = Math.round((t - ts.short_term_lufs_start_seconds) / ts.hop_seconds)
    const m = ts.momentary_lufs[i]
    const s = si >= 0 ? ts.short_term_lufs[si] : null
    return { t, momentary: m !== null && m > -70 ? m : null, shortTerm: s !== null && s !== undefined && s > -70 ? s : null }
  }))
  const integrated = report.loudness.integrated_lufs
  return (
    <div dir="ltr"><ResponsiveContainer width="100%" height={240}>
      <LineChart data={rows} margin={{ top: 8, right: 12, bottom: 0, left: -12 }}>
        <CartesianGrid stroke="#18241F" vertical={false} />
        <XAxis dataKey="t" type="number" domain={['dataMin', 'dataMax']} tickFormatter={(v) => fmtDuration(v).replace(/\.\d$/, '')} {...AXIS} />
        <YAxis domain={[-40, 0]} allowDataOverflow {...AXIS} />
        <Tooltip {...TIP} labelFormatter={(v) => fmtDuration(Number(v))} formatter={(v: number) => `${fmt(v, 1)} LUFS`} />
        <Legend wrapperStyle={{ fontSize: 12, color: '#A8A8B0' }} />
        {integrated !== null && (
          <ReferenceLine y={integrated} stroke="#BDF2D8" strokeDasharray="4 4"
            label={{ value: `${t('integrated')} ${fmt(integrated)} LUFS`, fill: '#BDF2D8', fontSize: 11, position: 'insideBottomRight' }} />
        )}
        <Line dataKey="momentary" name={t('Momentary (400 ms)')} stroke="#1F6B4C" dot={false} strokeWidth={1} isAnimationActive={false} connectNulls={false} />
        <Line dataKey="shortTerm" name={t('Short-term (3 s)')} stroke="#3DDC97" dot={false} strokeWidth={1.75} isAnimationActive={false} connectNulls={false} />
      </LineChart>
    </ResponsiveContainer></div>
  )
}

const FREQ_TICKS = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
const hz = (f: number) => (f >= 1000 ? `${f / 1000}k` : `${f}`)

export function SpectrumChart({ report }: { report: Report }) {
  const t = useT()
  const sp = report.spectrum
  const rows = sp.band_centers_hz.map((f, i) => ({
    f,
    level: sp.band_levels_dbfs[i],
    side: sp.side_band_levels_dbfs ? sp.side_band_levels_dbfs[i] : null,
  }))
  return (
    <div dir="ltr"><ResponsiveContainer width="100%" height={240}>
      <AreaChart data={rows} margin={{ top: 8, right: 12, bottom: 0, left: -12 }}>
        <CartesianGrid stroke="#18241F" />
        <XAxis dataKey="f" type="number" scale="log" domain={[20, 20000]} ticks={FREQ_TICKS} tickFormatter={hz} allowDataOverflow {...AXIS} />
        <YAxis domain={[-90, 0]} allowDataOverflow {...AXIS} />
        <Tooltip {...TIP} labelFormatter={(v) => `${hz(Math.round(Number(v)))} Hz`} formatter={(v: number) => `${fmt(v, 1)} dBFS`} />
        <Legend wrapperStyle={{ fontSize: 12, color: '#A8A8B0' }} />
        <Area dataKey="level" baseValue={-90} name={t('Mix (L/R average)')} stroke="#3DDC97" fill="#3DDC97" fillOpacity={0.14} strokeWidth={2} isAnimationActive={false} connectNulls />
        {sp.side_band_levels_dbfs && (
          <Area dataKey="side" baseValue={-90} name={t('Side (L−R)')} stroke="#7FA7D9" fill="none" strokeWidth={1.25} isAnimationActive={false} connectNulls />
        )}
      </AreaChart>
    </ResponsiveContainer></div>
  )
}
