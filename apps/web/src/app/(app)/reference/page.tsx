'use client'
import Link from 'next/link'
import { useRouter } from 'next/navigation'
import { useCallback, useEffect, useId, useState } from 'react'
import { CartesianGrid, ComposedChart, Line, ReferenceArea, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts'
import { CompareView } from '@/components/compare-view'
import { Uploader } from '@/components/uploader'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { api, ApiError } from '@/lib/api'
import { useI18n } from '@/lib/i18n/client'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile, ChainModule } from '@/lib/types'
import { cn, fmt } from '@/lib/utils'

type Project = { id: string; name: string }
type Row = { label: string; unit: string; mix: number | null; ref: number | null; difference: number | null }
type Region = {
  key: string; label: string; range_hz: [number, number]; measured: boolean; reason?: string
  mix_db?: number; ref_db?: number; difference_db?: number; noticeable?: boolean; verdict?: string
  width?: { mix_side_db: number; ref_side_db: number; difference_db: number } | null
}
type Comparison = {
  mix_file_id: string; reference_file_id: string; mix_name: string; reference_name: string
  band_centers_hz: number[]; difference_db: (number | null)[]; difference_smoothed_db: (number | null)[]
  compared_up_to_hz: number; regions: Region[]; metrics: Record<'loudness' | 'dynamics' | 'stereo', Row[]>
  loudness_gap_lu: number; notes: string[]; suggested_chain: ChainModule[]; suggested_target_lufs: number
  match_amount: number; method: string
}

const AXIS = { stroke: '#2E4038', tick: { fill: '#8E8E96', fontSize: 11 } }
const TICKS = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
const hz = (f: number) => (f >= 1000 ? `${f / 1000}k` : `${f}`)
const MASTERABLE = ['original', 'render', 'master']

export default function ReferenceStudio() {
  const router = useRouter()
  const { t } = useI18n()
  const [projects, setProjects] = useState<Project[] | null>(null)
  const [projectId, setProjectId] = useState('')
  const [files, setFiles] = useState<(AudioFile & { reports: number })[]>([])
  const [mixId, setMixId] = useState('')
  const [refId, setRefId] = useState('')
  const [amount, setAmount] = useState(0.5)
  const [cmp, setCmp] = useState<Comparison | null>(null)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const ids = { project: useId(), mix: useId(), ref: useId(), amount: useId() }

  useEffect(() => {
    ;(async () => {
      const { data, error } = await createClient().from('projects').select('id, name').eq('status', 'active')
        .order('created_at', { ascending: false })
      if (error) return setError(error.message)
      setProjects(data ?? [])
      if (data?.[0]) setProjectId(data[0].id)
    })()
  }, [])

  const load = useCallback(async () => {
    if (!projectId) return
    const { data } = await createClient().from('audio_files').select('*, analysis_reports(count)')
      .eq('project_id', projectId).eq('status', 'ready').in('role', [...MASTERABLE, 'reference'])
      .order('created_at', { ascending: false })
    const rows = ((data as any[]) ?? []).map((f) => ({ ...f, reports: f.analysis_reports?.[0]?.count ?? 0 }))
    setFiles(rows)
    setMixId((m) => (rows.some((f) => f.id === m) ? m : rows.find((f) => MASTERABLE.includes(f.role))?.id ?? ''))
    setRefId((r) => (rows.some((f) => f.id === r) ? r : rows.find((f) => f.role === 'reference')?.id ?? ''))
  }, [projectId])

  useEffect(() => { setCmp(null); void load() }, [load])
  // a freshly uploaded reference needs its analysis before it can be compared
  useEffect(() => {
    if (!files.some((f) => f.reports === 0)) return
    const timer = setInterval(() => void load(), 2500)
    return () => clearInterval(timer)
  }, [files, load])

  async function run(m = amount) {
    setError(null)
    setBusy(true)
    try {
      setCmp(await api<Comparison>('/v1/reference/compare', {
        method: 'POST', body: JSON.stringify({ mix_file_id: mixId, reference_file_id: refId, match_amount: m }),
      }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('The comparison failed.'))
    } finally {
      setBusy(false)
    }
  }

  function masterToward() {
    if (!cmp) return
    sessionStorage.setItem('souqlab:master-preset', JSON.stringify({
      fileId: cmp.mix_file_id, name: t('Toward {name}', { name: cmp.reference_name.replace(/\.[^.]+$/, '') }).slice(0, 120),
      target_lufs: cmp.suggested_target_lufs, chain: cmp.suggested_chain,
    }))
    router.push(`/files/${cmp.mix_file_id}/master`)
  }

  const mixes = files.filter((f) => MASTERABLE.includes(f.role ?? 'original'))
  const refs = files.filter((f) => f.role === 'reference')
  const ready = (id: string) => (files.find((f) => f.id === id)?.reports ?? 0) > 0

  return (
    <div className="flex flex-col gap-5">
      <div>
        <div className="label">{t('Reference Studio')}</div>
        <h1 className="mt-1 font-display text-3xl font-semibold">{t('Compare with a reference')}</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          {t('Upload a released song you like and compare your mix with it: tonal balance region by region, low end, dynamics, loudness and width. The tonal comparison is level-matched, so a louder reference does not look brighter or fuller. Every number comes from the two files’ measurements.')}
        </p>
      </div>
      {error && <Card className="text-sm text-red-300">{error}</Card>}
      {projects && projects.length === 0 && <Card className="text-sm text-fg-muted">{t('Create a project and upload a mix first.')}</Card>}
      {projects && projects.length > 0 && (
        <div className="grid gap-5 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
          <Card>
            <CardHeader title={t('Choose what to compare')} />
            <div className="flex flex-col gap-3 text-sm">
              <label htmlFor={ids.project} className="flex flex-col gap-1 text-fg-muted">{t('Project')}
                <select id={ids.project} className="min-h-[40px] rounded-lg border border-ink-500 bg-ink px-3 text-fg" value={projectId} onChange={(e) => setProjectId(e.target.value)}>
                  {projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
                </select>
              </label>
              <label htmlFor={ids.mix} className="flex flex-col gap-1 text-fg-muted">{t('Your mix')}
                <select id={ids.mix} className="min-h-[40px] rounded-lg border border-ink-500 bg-ink px-3 text-fg" value={mixId} onChange={(e) => setMixId(e.target.value)}>
                  {mixes.length === 0 && <option value="">{t('No mix in this project')}</option>}
                  {mixes.map((f) => <option key={f.id} value={f.id}>{f.original_filename}{f.role !== 'original' ? ` (${t(f.role ?? '')})` : ''}</option>)}
                </select>
              </label>
              <label htmlFor={ids.ref} className="flex flex-col gap-1 text-fg-muted">{t('Reference')}
                <select id={ids.ref} className="min-h-[40px] rounded-lg border border-ink-500 bg-ink px-3 text-fg" value={refId} onChange={(e) => setRefId(e.target.value)}>
                  {refs.length === 0 && <option value="">{t('Upload a reference first')}</option>}
                  {refs.map((f) => <option key={f.id} value={f.id}>{f.original_filename}{ready(f.id) ? '' : ` (${t('being measured…')})`}</option>)}
                </select>
              </label>
              <Button className="w-fit" disabled={!mixId || !refId || busy || !ready(mixId) || !ready(refId)} onClick={() => void run()}>
                {busy ? t('Comparing…') : t('Compare')}
              </Button>
            </div>
          </Card>
          {projectId && <Uploader projectId={projectId} role="reference" onUploaded={load} />}
        </div>
      )}
      {cmp && <Result cmp={cmp} amount={amount} amountId={ids.amount}
        onAmount={(v) => { setAmount(v); void run(v) }} onMaster={masterToward} />}
    </div>
  )
}

function Result({ cmp, amount, amountId, onAmount, onMaster }: {
  cmp: Comparison; amount: number; amountId: string; onAmount: (v: number) => void; onMaster: () => void
}) {
  const { t } = useI18n()
  const rows = cmp.band_centers_hz.map((f, i) => ({ f, d: cmp.difference_smoothed_db[i] }))
  const lufs = (k: 'mix' | 'ref') => cmp.metrics.loudness[0][k]
  return (
    <>
      <Card>
        <CardHeader title={t('{mix} vs {ref}', { mix: cmp.mix_name, ref: cmp.reference_name })} hint={t('level-matched tonal balance')} />
        <div className="grid gap-6 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
          <div>
            <div dir="ltr"><ResponsiveContainer width="100%" height={240}>
              <ComposedChart data={rows} margin={{ top: 8, right: 12, bottom: 0, left: -12 }}>
                <CartesianGrid stroke="#18241F" />
                <XAxis dataKey="f" type="number" scale="log" domain={[20, 20000]} ticks={TICKS} tickFormatter={hz} allowDataOverflow {...AXIS} />
                <YAxis domain={[-9, 9]} allowDataOverflow {...AXIS} />
                <ReferenceArea y1={-1.5} y2={1.5} fill="#3DDC97" fillOpacity={0.06} />
                <ReferenceLine y={0} stroke="#5A5A62" />
                <Tooltip contentStyle={{ background: '#0E1713', border: '1px solid #2E4038', borderRadius: 8, fontSize: 12 }}
                  labelFormatter={(v) => `${hz(Math.round(Number(v)))} Hz`} formatter={(v: number) => [`${fmt(v, 1, true)} dB`, t('Your mix vs reference')]} />
                <Line dataKey="d" stroke="#3DDC97" dot={false} strokeWidth={2} isAnimationActive={false} connectNulls={false} />
              </ComposedChart>
            </ResponsiveContainer></div>
            <p className="mt-1 text-xs text-fg-faint">{t('Above 0: your mix has more energy there than the reference. The shaded band (±1.5 dB) counts as close.')}</p>
          </div>
          <ul className="flex flex-col gap-2 text-sm">
            {cmp.regions.map((r) => (
              <li key={r.key} className="flex items-baseline justify-between gap-3">
                <span>
                  <span className="font-medium">{t(r.label)}</span>{' '}
                  <span dir="ltr" className="text-xs text-fg-faint">{hz(r.range_hz[0])}–{hz(r.range_hz[1])} Hz</span>
                </span>
                {r.measured ? (
                  <span className={cn('text-end text-xs', r.noticeable ? 'text-brand' : 'text-fg-muted')}>
                    <span className="font-mono">{fmt(r.difference_db, 1, true)} dB</span> · {t(r.verdict ?? '')}
                    {r.width && Math.abs(r.width.difference_db) >= 3 && <span className="block text-fg-faint">{t(r.width.difference_db > 0 ? 'wider by {n} dB of side' : 'narrower by {n} dB of side', { n: fmt(Math.abs(r.width.difference_db), 1) })}</span>}
                  </span>
                ) : <span className="text-xs text-fg-faint">{t('not compared: {reason}', { reason: t(r.reason ?? '') })}</span>}
              </li>
            ))}
          </ul>
        </div>
        {cmp.notes.map((n, i) => <p key={i} className="mt-3 text-sm text-brand">{n}</p>)}
      </Card>

      <div className="grid gap-5 lg:grid-cols-3">
        {(['loudness', 'dynamics', 'stereo'] as const).map((k) => (
          <Card key={k}>
            <CardHeader title={k === 'loudness' ? t('Loudness') : k === 'dynamics' ? t('Dynamics') : t('Stereo and low end')} />
            <dl className="grid grid-cols-[minmax(0,1fr)_auto_auto] gap-x-4 gap-y-1 text-sm">
              <dt className="text-xs text-fg-faint" /><dd className="text-end text-xs text-fg-faint">{t('mix')}</dd><dd className="text-end text-xs text-fg-faint">{t('reference')}</dd>
              {cmp.metrics[k].map((m) => (
                <div key={m.label} className="contents">
                  <dt className="text-fg-muted">{t(m.label)}{m.unit ? <span className="text-xs text-fg-faint"> {t(m.unit)}</span> : null}</dt>
                  <dd className="text-end font-mono">{fmt(m.mix, 2)}</dd>
                  <dd className="text-end font-mono">{fmt(m.ref, 2)}</dd>
                </div>
              ))}
            </dl>
          </Card>
        ))}
      </div>

      <div className="grid gap-5 lg:grid-cols-2">
        <Card>
          <CardHeader title={t('Listen')} hint={t('loudness-matched')} />
          <CompareView originalId={cmp.reference_file_id} processedId={cmp.mix_file_id} originalLufs={lufs('ref')}
            processedLufs={lufs('mix')} labels={['reference', 'your mix']} />
        </Card>
        <Card>
          <CardHeader title={t('Move toward the reference')} hint={t(cmp.suggested_chain.length === 1 ? '{n} EQ move' : '{n} EQ moves', { n: cmp.suggested_chain.length })} />
          <div className="flex flex-col gap-3 text-sm">
            <div className="grid grid-cols-[130px_minmax(0,1fr)_48px] items-center gap-3">
              <label htmlFor={amountId} className="text-fg-muted">{t('How far')}</label>
              <input id={amountId} dir="ltr" type="range" min={0.25} max={1} step={0.25} value={amount} className="accent-brand"
                onChange={(e) => onAmount(Number(e.target.value))} />
              <span className="font-mono text-xs">{Math.round(amount * 100)}%</span>
            </div>
            {cmp.suggested_chain.length === 0 ? <p className="text-fg-muted">{t('No region differs by more than 1 dB: nothing to move.')}</p> : (
              <ul className="flex flex-col gap-1">
                {cmp.suggested_chain.map((m, i) => (
                  <li key={i} className="font-mono text-xs">
                    {m.type === 'low_shelf' ? t('Low shelf') : m.type === 'high_shelf' ? t('High shelf') : t('Bell')} {hz(m.params.freq_hz)} Hz {fmt(m.params.gain_db, 1, true)} dB{m.params.q ? ` · Q ${m.params.q}` : ''}
                  </li>
                ))}
              </ul>
            )}
            <p className="text-xs text-fg-faint">
              {t('Broad moves only, at most 4 dB each. A reference is a guide, not a target: trust your ears on the A/B.')}
            </p>
            <div className="flex flex-wrap items-center gap-3">
              <Button onClick={onMaster}>{t('Master toward this reference')}</Button>
              <span className="text-xs text-fg-muted">{t('Opens the Mastering Studio with these EQ moves and a {n} LUFS target.', { n: fmt(cmp.suggested_target_lufs, 1) })}</span>
            </div>
            <Link href={`/files/${cmp.mix_file_id}`} className="text-xs underline hover:text-brand">{t('Open your mix')}</Link>
          </div>
        </Card>
      </div>
      <p className="text-xs text-fg-faint">{cmp.method}</p>
    </>
  )
}
