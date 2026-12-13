'use client'
import { useParams } from 'next/navigation'
import Link from 'next/link'
import { useCallback, useEffect, useState } from 'react'
import { RecommendationList } from '@/components/doctor/recommendations'
import { TrendChart } from '@/components/doctor/trend-chart'
import { LoudnessChart, SpectrumChart } from '@/components/report/charts'
import { Findings, MetricGrid, StereoAndLevels, TonalBalance } from '@/components/report/sections'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { CompareView } from '@/components/compare-view'
import { DownloadButton } from '@/components/download-button'
import { ExportPanel } from '@/components/export-panel'
import { WaveformPlayer } from '@/components/waveform-player'
import { useI18n } from '@/lib/i18n/client'
import { createClient } from '@/lib/supabase/client'
import { api, ApiError } from '@/lib/api'
import type { AudioFile, Diagnosis, Job, Recommendation, Report } from '@/lib/types'
import { fmtDuration } from '@/lib/utils'

type ReportRow = { id: string; report: Report; diagnosis: Diagnosis | null; created_at: string }

export default function FilePage() {
  const params = useParams<{ id: string }>()
  const { t, dateTime } = useI18n()
  const [file, setFile] = useState<AudioFile | null>(null)
  const [row, setRow] = useState<ReportRow | null>(null)
  const [recs, setRecs] = useState<Recommendation[]>([])
  const [renders, setRenders] = useState<AudioFile[]>([])
  const [parent, setParent] = useState<AudioFile | null>(null)
  const [parentLufs, setParentLufs] = useState<number | null>(null)
  const [job, setJob] = useState<Job | null>(null)
  const [error, setError] = useState<string | null>(null)

  const load = useCallback(async () => {
    const supabase = createClient()
    const [f, r, kids] = await Promise.all([
      supabase.from('audio_files').select('*').eq('id', params.id).maybeSingle(),
      supabase.from('analysis_reports').select('id, report, diagnosis, created_at').eq('audio_file_id', params.id)
        .order('created_at', { ascending: false }).limit(1).maybeSingle(),
      supabase.from('audio_files').select('*').eq('parent_file_id', params.id).eq('status', 'ready')
        .in('role', ['render', 'master', 'export']).order('created_at', { ascending: false }),
    ])
    if (f.error || r.error) return setError((f.error ?? r.error)!.message)
    if (!f.data) return setError(t('File not found.'))
    const fileRow = f.data as AudioFile
    setFile(fileRow)
    setRow(r.data as ReportRow | null)
    setRenders((kids.data as AudioFile[]) ?? [])
    if (fileRow.parent_file_id) {
      const p = await supabase.from('audio_files').select('*').eq('id', fileRow.parent_file_id).maybeSingle()
      setParent(p.data as AudioFile | null)
      const pr = await supabase.from('analysis_reports').select('report').eq('audio_file_id', fileRow.parent_file_id)
        .order('created_at', { ascending: false }).limit(1).maybeSingle()
      setParentLufs((pr.data?.report as Report | undefined)?.loudness.integrated_lufs ?? null)
    }
    if (r.data?.id) {
      const rr = await supabase.from('mix_recommendations').select('*').eq('report_id', r.data.id)
      const order = { high: 0, medium: 1, low: 2, info: 3 }
      setRecs(((rr.data as Recommendation[]) ?? []).sort((a, b) => order[a.severity] - order[b.severity]))
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params.id])

  useEffect(() => { void load() }, [load])

  // a re-analysis in progress
  useEffect(() => {
    if (!job || !['queued', 'running'].includes(job.status)) return
    const timer = setInterval(async () => {
      const j = await api<Job>(`/v1/jobs/${job.id}`)
      setJob(j)
      if (j.status === 'succeeded') void load()
    }, 1500)
    return () => clearInterval(timer)
  }, [job, load])

  async function reanalyze() {
    try {
      setJob(await api<Job>(`/v1/audio-files/${params.id}/analyze`, { method: 'POST' }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Could not start the analysis.'))
    }
  }

  if (error) return <Card className="text-sm text-red-300">{error}</Card>
  if (!file) return <p className="text-fg-muted">{t('Loading…')}</p>
  const r = row?.report

  function downloadJson() {
    if (!row) return
    const blob = new Blob([JSON.stringify(row.report, null, 2)], { type: 'application/json' })
    const a = document.createElement('a')
    a.href = URL.createObjectURL(blob)
    a.download = `${file!.original_filename}.analysis.json`
    a.click()
    URL.revokeObjectURL(a.href)
  }

  return (
    <div className="flex flex-col gap-5">
      <div className="flex flex-wrap items-end justify-between gap-3">
        <div className="min-w-0">
          <Link href={`/projects/${file.project_id}`} className="label hover:text-brand"><span className="rtl:hidden">←</span><span className="ltr:hidden">→</span> {t('Project')}</Link>
          <h1 className="mt-1 truncate font-display text-3xl font-semibold">{file.original_filename}</h1>
          <div className="mt-1 text-xs text-fg-faint">
            <span className="font-mono">{file.format?.toUpperCase()} · {file.codec} · {file.bit_depth ? `${file.bit_depth}-bit · ` : ''}{(file.sample_rate ?? 0) / 1000} kHz ·{' '}
            {file.channels === 1 ? 'mono' : 'stereo'} · {fmtDuration(file.duration_seconds)}</span> ·{' '}
            {file.role === 'render' ? t('processed render') : file.role === 'master' ? t('master') : file.role === 'export' ? t('export') : t('original, read-only')}
          </div>
          {parent && <div className="mt-1 text-sm text-fg-muted">{t('Rendered from')} <Link className="text-brand hover:underline" href={`/files/${parent.id}`}>{parent.original_filename}</Link></div>}
        </div>
        <div className="flex flex-wrap items-start gap-2">
          <DownloadButton fileId={file.id} primary={file.role === 'render' || file.role === 'master'}
            label={file.role === 'render' || file.role === 'master' ? 'Download WAV (32-bit float)' : 'Download'} />
          {file.role !== 'export' && (
            <Link href={`/files/${file.id}/master`} className="inline-flex min-h-[40px] items-center rounded-lg border border-brand px-4 text-sm font-semibold text-brand hover:bg-brand/10">{t('Master this')}</Link>
          )}
          {row?.diagnosis && <Link href={`/files/${file.id}/correct`} className="inline-flex min-h-[40px] items-center rounded-lg bg-brand px-4 text-sm font-semibold text-ink hover:bg-[#6BE8B1]">{t('Correct this mix')}</Link>}
          {row && <button onClick={downloadJson} className="min-h-[40px] rounded-lg border border-ink-500 px-4 text-sm hover:bg-ink-700">{t('Download report (JSON)')}</button>}
        </div>
      </div>

      <Card><WaveformPlayer fileId={file.id} /></Card>

      {(file.role === 'render' || file.role === 'master') && parent && (
        <div className="grid gap-5 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
          <Card>
            <CardHeader title={t('Before / after')} hint={t('whole track')} />
            <CompareView originalId={parent.id} processedId={file.id} originalLufs={parentLufs}
              processedLufs={r?.loudness.integrated_lufs ?? null} />
          </Card>
          <Card><CardHeader title={t('Download')} hint={t('choose a format')} /><ExportPanel fileId={file.id} /></Card>
        </div>
      )}

      {!r ? (
        <Card className="text-sm text-fg-muted">{t('No analysis report yet. It appears here once the worker has measured this file.')}</Card>
      ) : (
        <>
          <MetricGrid r={r} />
          <div className="grid gap-5 lg:grid-cols-2">
            <Card><CardHeader title={t('Loudness over time')} hint="LUFS" /><LoudnessChart report={r} /></Card>
            <Card><CardHeader title={t('Spectrum')} hint={t('dBFS per 1/6 octave')} /><SpectrumChart report={r} /></Card>
          </div>
          <Card>
            <CardHeader title={t('Mix Doctor')} hint={row?.diagnosis ? t('{n} to look at', { n: recs.filter((x) => x.status !== 'dismissed').length }) : undefined} />
            {!row?.diagnosis ? (
              <div className="flex flex-col gap-3 text-sm text-fg-muted">
                <p>{t('This report was made before Mix Doctor existed. Analyse the file again to get a diagnosis and corrections.')}</p>
                {job && ['queued', 'running'].includes(job.status)
                  ? <Progress value={job.progress} label={t('Analysis progress')} />
                  : <Button className="w-fit" onClick={() => void reanalyze()}>{t('Run Mix Doctor')}</Button>}
                {job?.status === 'failed' && <p className="text-red-300">{job.error_message}</p>}
              </div>
            ) : (
              <div className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_minmax(0,1fr)]">
                <RecommendationList recs={recs} onStatus={(id, status) => setRecs((xs) => xs.map((x) => (x.id === id ? { ...x, status } : x)))} />
                <div>
                  <div className="label mb-2">{t('Spectrum against its own trend')}</div>
                  <TrendChart report={r} diagnosis={row.diagnosis} />
                </div>
              </div>
            )}
          </Card>
          <div className="grid gap-5 lg:grid-cols-2">
            <Card><CardHeader title={t('Measured problems')} hint={t('{n} found', { n: r.findings.length })} /><Findings findings={r.findings} /></Card>
            <div className="flex flex-col gap-5">
              <Card><CardHeader title={t('Tonal balance')} /><TonalBalance r={r} /></Card>
              <Card><CardHeader title={t('Stereo, peaks and defects')} /><StereoAndLevels r={r} /></Card>
            </div>
          </div>
          {renders.length > 0 && (
            <Card>
              <CardHeader title={t('Renders, masters and exports')} hint={`${renders.length}`} />
              <ul className="divide-y divide-ink-600">
                {renders.map((x) => (
                  <li key={x.id} className="flex items-center justify-between gap-3 py-2 text-sm">
                    <Link href={`/files/${x.id}`} className="truncate hover:text-brand">{x.original_filename}</Link>
                    <span className="flex items-center gap-3">
                      <span className="font-mono text-xs text-fg-faint">{dateTime(x.created_at)}</span>
                      <DownloadButton fileId={x.id} label="Download" />
                    </span>
                  </li>
                ))}
              </ul>
            </Card>
          )}
          <p className="text-xs text-fg-faint">
            DSP {r.dsp_version} · {t('settings')} {r.settings_hash} · {t('validation')} {r.validation.passed ? t('passed') : t('failed')} · {r.spectrum.method}
          </p>
        </>
      )}
    </div>
  )
}
