'use client'
import { Bar, CartesianGrid, ComposedChart, Legend, Line, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts'
import type { Diagnosis, Report } from '@/lib/types'
import { useT } from '@/lib/i18n/client'
import { fmt } from '@/lib/utils'

const AXIS = { stroke: '#2E4038', tick: { fill: '#8E8E96', fontSize: 11 } }
const TIP = { contentStyle: { background: '#0E1713', border: '1px solid #2E4038', borderRadius: 8, fontSize: 12 }, labelStyle: { color: '#A8A8B0' } }
const TICKS = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
const hz = (f: number) => (f >= 1000 ? `${f / 1000}k` : `${f}`)

/** The mix spectrum against its own smoothed trend, and how far each band sits from it. */
export function TrendChart({ report, diagnosis }: { report: Report; diagnosis: Diagnosis }) {
  const tr = useT()
  const t = diagnosis.spectrum_trend
  const rows = t.band_centers_hz.map((f, i) => ({
    f, level: report.spectrum.band_levels_dbfs[i], trend: t.trend_dbfs[i], dev: t.deviation_db[i],
  }))
  return (
    <div className="flex flex-col gap-4">
      <ResponsiveContainer width="100%" height={200}>
        <ComposedChart data={rows} margin={{ top: 8, right: 12, bottom: 0, left: -12 }}>
          <CartesianGrid stroke="#18241F" />
          <XAxis dataKey="f" type="number" scale="log" domain={[20, 20000]} ticks={TICKS} tickFormatter={hz} allowDataOverflow {...AXIS} />
          <YAxis domain={['auto', 'auto']} {...AXIS} />
          <Tooltip {...TIP} labelFormatter={(v) => `${hz(Math.round(Number(v)))} Hz`} formatter={(v: number) => `${fmt(v, 1)} dBFS`} />
          <Legend wrapperStyle={{ fontSize: 12, color: '#A8A8B0' }} />
          <Line dataKey="level" name={tr('Mix')} stroke="#3DDC97" dot={false} strokeWidth={2} isAnimationActive={false} connectNulls />
          <Line dataKey="trend" name={tr('Its own trend')} stroke="#7FA7D9" dot={false} strokeDasharray="5 4" strokeWidth={1.5} isAnimationActive={false} connectNulls={false} />
        </ComposedChart>
      </ResponsiveContainer>
      <ResponsiveContainer width="100%" height={140}>
        <ComposedChart data={rows} margin={{ top: 4, right: 12, bottom: 0, left: -12 }}>
          <CartesianGrid stroke="#18241F" vertical={false} />
          <XAxis dataKey="f" type="number" scale="log" domain={[20, 20000]} ticks={TICKS} tickFormatter={hz} allowDataOverflow {...AXIS} />
          <YAxis domain={[-8, 8]} allowDataOverflow {...AXIS} />
          <ReferenceLine y={0} stroke="#2E4038" />
          <Tooltip {...TIP} labelFormatter={(v) => `${hz(Math.round(Number(v)))} Hz`} formatter={(v: number) => tr('{n} dB vs trend', { n: fmt(v, 1, true) })} />
          <Bar dataKey="dev" name={tr('Above / below trend')} fill="#3DDC97" isAnimationActive={false} />
        </ComposedChart>
      </ResponsiveContainer>
      {diagnosis.notes.map((n, i) => <p key={i} className="text-xs text-fg-faint">{n}</p>)}
    </div>
  )
}
