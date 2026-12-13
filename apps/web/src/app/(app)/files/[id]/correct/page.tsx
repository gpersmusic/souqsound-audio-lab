'use client'
import { useParams } from 'next/navigation'
import Link from 'next/link'
import { useCallback, useEffect, useMemo, useState } from 'react'
import { ABPlayer } from '@/components/correct/ab-player'
import { ChainEditor } from '@/components/correct/chain-editor'
import { RecommendationList } from '@/components/doctor/recommendations'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Progress } from '@/components/ui/progress'
import { CompareView } from '@/components/compare-view'
import { DownloadButton } from '@/components/download-button'
import { ExportPanel } from '@/components/export-panel'
import { WaveformPlayer } from '@/components/waveform-player'
import { api, ApiError } from '@/lib/api'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile, ChainModule, Job, ModuleSpec, PreviewResult, Recommendation, RenderResult } from '@/lib/types'
import { cn, fmt, fmtDuration } from '@/lib/utils'

type Saved = { id: string; chain: ChainModule[]; chain_hash: string }

const METRIC_LABELS: Record<string, [string, string]> = {
  integrated_lufs: [tk('Integrated loudness'), 'LUFS'], true_peak_dbtp: [tk('True peak'), 'dBTP'],
  loudness_range_lu: [tk('Loudness range'), 'LU'], crest_factor_db: [tk('Crest factor'), 'dB'],
  correlation: [tk('L/R correlation'), ''], low_band_correlation: [tk('Low-end correlation'), ''],
}

function usePoll(job: Job | null, onDone: (j: Job) => void) {
  const [state, setState] = useState<Job | null>(job)
  useEffect(() => setState(job), [job])
  useEffect(() => {
    if (!state || !['queued', 'running'].includes(state.status)) return
    const timer = setInterval(async () => {
      const j = await api<Job>(`/v1/jobs/${state.id}`)
      setState(j)
      if (!['queued', 'running'].includes(j.status)) onDone(j)
    }, 1200)
    return () => clearInterval(timer)
  }, [state, onDone])
  return state
}

export default function CorrectPage() {
  const params = useParams<{ id: string }>()
  const { t } = useI18n()
  const [file, setFile] = useState<AudioFile | null>(null)
  const [recs, setRecs] = useState<Recommendation[]>([])
  const [selected, setSelected] = useState<Set<string>>(new Set())
  const [specs, setSpecs] = useState<ModuleSpec[]>([])
  const [chain, setChain] = useState<ChainModule[]>([])
  const [name, setName] = useState(() => t('Mix Doctor fixes'))
  const [saved, setSaved] = useState<Saved | null>(null)
  const [start, setStart] = useState(0)
  const [cursor, setCursor] = useState(0)
  const [previewJob, setPreviewJob] = useState<Job | null>(null)
  const [preview, setPreview] = useState<PreviewResult | null>(null)
  const [renderJob, setRenderJob] = useState<Job | null>(null)
  const [rendered, setRendered] = useState<RenderResult | null>(null)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    const supabase = createClient()
    ;(async () => {
      try {
        const [f, r, m] = await Promise.all([
          supabase.from('audio_files').select('*').eq('id', params.id).maybeSingle(),
          supabase.from('analysis_reports').select('id').eq('audio_file_id', params.id).not('diagnosis', 'is', null)
            .order('created_at', { ascending: false }).limit(1).maybeSingle(),
          api<{ modules: ModuleSpec[] }>('/v1/modules'),
        ])
        if (!f.data) return setError(t('File not found.'))
        setFile(f.data as AudioFile)
        setSpecs(m.modules)
        if (!r.data) return setError(t('Run Mix Doctor on this file first (open the file and press “Run Mix Doctor”).'))
        const rr = await supabase.from('mix_recommendations').select('*').eq('report_id', r.data.id)
        const order = { high: 0, medium: 1, low: 2, info: 3 }
        const list = ((rr.data as Recommendation[]) ?? []).sort((a, b) => order[a.severity] - order[b.severity])
        setRecs(list)
        // pre-select corrections for medium and high issues; low ones are opt-in
        setSelected(new Set(list.filter((x) => x.suggested_correction && x.status !== 'dismissed' && x.severity !== 'low').map((x) => x.id)))
      } catch (e) {
        setError(e instanceof ApiError ? e.message : t('Could not load this file.'))
      }
    })()
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params.id])

  // rebuild the chain from the ticked recommendations (manual modules are kept)
  const rebuild = useCallback(async (ids: Set<string>) => {
    try {
      const res = await api<{ chain: ChainModule[] }>(`/v1/audio-files/${params.id}/suggested-chain`, {
        method: 'POST', body: JSON.stringify({ recommendation_ids: Array.from(ids) }),
      })
      setChain((old) => [...res.chain, ...old.filter((m) => !m.source)])
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Could not build the chain.'))
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params.id])

  useEffect(() => { if (recs.length) void rebuild(selected) }, [recs.length, selected, rebuild])

  function toggle(id: string) {
    setSelected((s) => {
      const n = new Set(s)
      if (n.has(id)) n.delete(id); else n.add(id)
      return n
    })
  }

  const chainKey = useMemo(() => JSON.stringify(chain.map((m) => [m.type, m.params, m.bypass])), [chain])
  const savedKey = saved ? JSON.stringify(saved.chain.map((m) => [m.type, m.params, m.bypass])) : null

  async function ensureSaved(): Promise<string> {
    if (saved && savedKey === chainKey) return saved.id
    const s = await api<Saved>('/v1/chains', {
      method: 'POST',
      body: JSON.stringify({ source_file_id: params.id, name, chain, parent_chain_id: saved?.id ?? null }),
    })
    setSaved(s)
    return s.id
  }

  async function runPreview() {
    setError(null)
    setPreview(null)
    try {
      const id = await ensureSaved()
      setPreviewJob(await api<Job>(`/v1/chains/${id}/preview`, {
        method: 'POST', body: JSON.stringify({ start_seconds: start, duration_seconds: 30 }),
      }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Preview failed to start.'))
    }
  }

  async function runRender() {
    setError(null)
    setRendered(null)
    try {
      const id = await ensureSaved()
      setRenderJob(await api<Job>(`/v1/chains/${id}/render`, { method: 'POST' }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Render failed to start.'))
    }
  }

  const pj = usePoll(previewJob, useCallback((j: Job) => { if (j.status === 'succeeded') setPreview(j.result as PreviewResult) }, []))
  const rj = usePoll(renderJob, useCallback((j: Job) => { if (j.status === 'succeeded') setRendered(j.result as RenderResult) }, []))
  const busy = (j: Job | null) => !!j && ['queued', 'running'].includes(j.status)

  if (!file) return error ? <Card className="text-sm text-red-300">{error}</Card> : <p className="text-fg-muted">{t('Loading…')}</p>
  const active = chain.filter((m) => !m.bypass).length

  return (
    <div className="flex flex-col gap-5">
      <div>
        <Link href={`/files/${file.id}`} className="label hover:text-brand"><span className="rtl:hidden">←</span><span className="ltr:hidden">→</span> {file.original_filename}</Link>
        <h1 className="mt-1 font-display text-3xl font-semibold">{t('Correct this mix')}</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          {t('Corrections are worked out from the measurements below by fixed rules, then applied by the processing engine. Your original file is never changed: a render is saved as a new file and measured again.')}
        </p>
      </div>
      {error && <Card className="text-sm text-red-300">{error}</Card>}

      <div className="grid gap-5 xl:grid-cols-[minmax(0,5fr)_minmax(0,6fr)]">
        <Card>
          <CardHeader title={t('Mix Doctor')} hint={t('tick what to correct')} />
          <RecommendationList recs={recs} selected={selected} onToggle={toggle}
            onStatus={(id, status) => {
              setRecs((xs) => xs.map((x) => (x.id === id ? { ...x, status } : x)))
              if (status === 'dismissed') setSelected((s) => { const n = new Set(s); n.delete(id); return n })
            }} />
        </Card>
        <Card>
          <CardHeader title={t('Processing chain')} hint={t('{n} active', { n: active })} />
          <div className="mb-3">
            <label className="label" htmlFor="chain-name">{t('Name')}</label>
            <Input id="chain-name" value={name} maxLength={200} onChange={(e) => setName(e.target.value)} />
          </div>
          <ChainEditor chain={chain} specs={specs} onChange={setChain} />
        </Card>
      </div>

      <Card>
        <CardHeader title={t('Listen before you render')} hint={t('30 s, loudness-matched A/B')} />
        <WaveformPlayer fileId={file.id} onTime={setCursor} />
        <div className="mt-4 flex flex-wrap items-end gap-3">
          <div>
            <label className="label" htmlFor="pv-start">{t('Start at (seconds)')}</label>
            <Input id="pv-start" type="number" min={0} step={0.1} className="w-32"
              value={start} onChange={(e) => setStart(Math.max(0, Number(e.target.value) || 0))} />
          </div>
          <Button variant="outline" onClick={() => setStart(Math.round(cursor * 10) / 10)}>{t('Use play position ({time})', { time: fmtDuration(cursor) })}</Button>
          <Button onClick={() => void runPreview()} disabled={busy(pj) || chain.length === 0}>{t('Preview')}</Button>
        </div>
        {busy(pj) && <div className="mt-4"><Progress value={pj!.progress} label={t('Preview progress')} /><p className="mt-1 text-xs text-fg-faint">{t(pj!.stage ?? "")}</p></div>}
        {pj?.status === 'failed' && <p className="mt-3 text-sm text-red-300">{pj.error_message}</p>}
        {preview && <div className="mt-5"><ABPlayer preview={preview} /></div>}
      </Card>

      <Card>
        <CardHeader title={t('Render the whole file')} />
        <p className="mb-3 text-sm text-fg-muted">
          {t('The full file is processed, saved as 32-bit float WAV, read back and checked sample by sample, then analysed again so you can see what changed.')}
        </p>
        <Button onClick={() => void runRender()} disabled={busy(rj) || chain.length === 0}>{t('Render')}</Button>
        {busy(rj) && <div className="mt-4"><Progress value={rj!.progress} label={t('Render progress')} /><p className="mt-1 text-xs text-fg-faint">{t(rj!.stage ?? "")}</p></div>}
        {rj?.status === 'failed' && <p className="mt-3 text-sm text-red-300">{rj.error_message}</p>}
        {rendered && <RenderSummary r={rendered} sourceId={params.id} />}
      </Card>
    </div>
  )
}

function RenderSummary({ r, sourceId }: { r: RenderResult; sourceId: string }) {
  const { t } = useI18n()
  const lufs = r.comparison?.metrics.integrated_lufs
  const checks: [string, boolean][] = [
    [t('Same length'), r.validation.same_length], [t('Same channels'), r.validation.same_channels],
    [t('Same sample rate'), r.validation.same_sample_rate], [t('Stored file matches the processed audio'), r.validation.stored_bit_exact],
    [t('New analysis passed its checks'), r.validation.report_valid],
  ]
  return (
    <div className="mt-5 flex flex-col gap-5">
      <div className="flex flex-wrap items-center gap-3">
        <span className="text-sm font-semibold text-brand">{t('Render validated')}</span>
        <DownloadButton fileId={r.render_file_id} primary label="Download WAV (32-bit float)" />
        <Link href={`/files/${r.render_file_id}`} className="text-sm underline hover:text-brand">{t('Open the processed file')}</Link>
      </div>
      <div className="grid gap-5 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
        <div>
          <div className="label mb-2">{t('Before / after, whole track')}</div>
          <CompareView originalId={sourceId} processedId={r.render_file_id}
            originalLufs={lufs?.before ?? null} processedLufs={lufs?.after ?? null} />
        </div>
        <div>
          <div className="label mb-2">{t('Download in another format')}</div>
          <ExportPanel fileId={r.render_file_id} />
        </div>
      </div>
      <ul className="grid gap-1 text-sm sm:grid-cols-2">
        {checks.map(([k, ok]) => <li key={k} className={ok ? 'text-fg-muted' : 'text-red-300'}>{ok ? '✓' : '✗'} {k}</li>)}
      </ul>
      {r.warnings.map((w, i) => <p key={i} className="text-sm text-brand">{w}</p>)}
      {r.comparison && (
        <div className="grid gap-5 lg:grid-cols-2">
          <div>
            <div className="label mb-2">{t('Before → after')}</div>
            <dl className="grid grid-cols-[minmax(0,1fr)_auto_auto] gap-x-5 gap-y-1 text-sm">
              {Object.entries(r.comparison.metrics).map(([k, v]) => (
                <div key={k} className="contents">
                  <dt className="text-fg-muted">{t(METRIC_LABELS[k]?.[0] ?? k)}</dt>
                  <dd dir="ltr" className="text-right font-mono">{fmt(v.before, 2)} → {fmt(v.after, 2)} {METRIC_LABELS[k]?.[1]}</dd>
                  <dd className="text-end font-mono text-fg-faint">{fmt(v.change, 2, true)}</dd>
                </div>
              ))}
            </dl>
          </div>
          <div>
            <div className="label mb-2">{t('Mix Doctor issues, measured again')}</div>
            <ul className="flex flex-col gap-1 text-sm">
              {r.comparison.issues.map((i, k) => (
                <li key={k} className="flex justify-between gap-3">
                  <span className={cn(i.still_flagged ? 'text-fg' : 'text-fg-muted')}>{i.still_flagged ? '•' : '✓'} {i.title}</span>
                  <span dir="ltr" className="font-mono text-xs">{fmt(i.before, 2)} → {i.after === null ? t('below threshold') : fmt(i.after, 2)} {i.after === null ? '' : i.unit}</span>
                </li>
              ))}
              {r.comparison.new_issues.map((i, k) => <li key={`n${k}`} className="text-brand">{t('New: {title}', { title: i.title })}</li>)}
            </ul>
          </div>
        </div>
      )}
    </div>
  )
}
