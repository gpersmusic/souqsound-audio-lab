'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { LoudnessChart, SpectrumChart } from '@/components/report/charts'
import { Findings, MetricGrid, StereoAndLevels, TonalBalance } from '@/components/report/sections'
import { Card, CardHeader } from '@/components/ui/card'
import { WaveformPlayer } from '@/components/waveform-player'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile, Report } from '@/lib/types'
import { fmtDuration } from '@/lib/utils'

type ReportRow = { id: string; report: Report; created_at: string }

export default function FilePage({ params }: { params: { id: string } }) {
  const [file, setFile] = useState<AudioFile | null>(null)
  const [row, setRow] = useState<ReportRow | null>(null)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    const supabase = createClient()
    ;(async () => {
      const [f, r] = await Promise.all([
        supabase.from('audio_files').select('*').eq('id', params.id).maybeSingle(),
        supabase.from('analysis_reports').select('id, report, created_at').eq('audio_file_id', params.id)
          .order('created_at', { ascending: false }).limit(1).maybeSingle(),
      ])
      if (f.error || r.error) return setError((f.error ?? r.error)!.message)
      if (!f.data) return setError('File not found.')
      setFile(f.data as AudioFile)
      setRow(r.data as ReportRow | null)
    })()
  }, [params.id])

  if (error) return <Card className="text-sm text-red-300">{error}</Card>
  if (!file) return <p className="text-fg-muted">Loading…</p>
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
          <Link href={`/projects/${file.project_id}`} className="label hover:text-amber">← Project</Link>
          <h1 className="mt-1 truncate font-display text-3xl font-semibold">{file.original_filename}</h1>
          <div className="mt-1 font-mono text-xs text-fg-faint">
            {file.format?.toUpperCase()} · {file.codec} · {file.bit_depth ? `${file.bit_depth}-bit · ` : ''}{(file.sample_rate ?? 0) / 1000} kHz ·{' '}
            {file.channels === 1 ? 'mono' : 'stereo'} · {fmtDuration(file.duration_seconds)} · original, read-only
          </div>
        </div>
        {row && <button onClick={downloadJson} className="min-h-[40px] rounded-lg border border-ink-500 px-4 text-sm hover:bg-ink-700">Download report (JSON)</button>}
      </div>

      <Card><WaveformPlayer fileId={file.id} /></Card>

      {!r ? (
        <Card className="text-sm text-fg-muted">No analysis report yet. It appears here once the worker has measured this file.</Card>
      ) : (
        <>
          <MetricGrid r={r} />
          <div className="grid gap-5 lg:grid-cols-2">
            <Card><CardHeader title="Loudness over time" hint="LUFS" /><LoudnessChart report={r} /></Card>
            <Card><CardHeader title="Spectrum" hint="dBFS per 1/6 octave" /><SpectrumChart report={r} /></Card>
          </div>
          <div className="grid gap-5 lg:grid-cols-2">
            <Card><CardHeader title="Measured problems" hint={`${r.findings.length} found`} /><Findings findings={r.findings} /></Card>
            <div className="flex flex-col gap-5">
              <Card><CardHeader title="Tonal balance" /><TonalBalance r={r} /></Card>
              <Card><CardHeader title="Stereo, peaks and defects" /><StereoAndLevels r={r} /></Card>
            </div>
          </div>
          <p className="text-xs text-fg-faint">
            DSP {r.dsp_version} · settings {r.settings_hash} · validation {r.validation.passed ? 'passed' : 'failed'} · {r.spectrum.method}
          </p>
        </>
      )}
    </div>
  )
}
