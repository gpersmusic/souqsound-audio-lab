'use client'
import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Progress } from '@/components/ui/progress'
import { api, ApiError } from '@/lib/api'
import type { Job } from '@/lib/types'
import { fmt } from '@/lib/utils'

const FORMATS = [
  { id: 'wav24', label: 'WAV 24-bit', hint: 'for mastering or distribution' },
  { id: 'wav16', label: 'WAV 16-bit (dithered)', hint: 'CD quality' },
  { id: 'wav32f', label: 'WAV 32-bit float', hint: 'keeps everything, even peaks above 0 dBFS' },
  { id: 'flac24', label: 'FLAC 24-bit', hint: 'lossless, smaller' },
  { id: 'flac16', label: 'FLAC 16-bit (dithered)', hint: 'lossless, smaller' },
  { id: 'mp3_320', label: 'MP3 320 kbps', hint: 'to share or listen' },
]

type Validation = { passed: boolean; export: { integrated_lufs: number | null; true_peak_dbtp: number | null }; warnings: string[] }

async function download(fileId: string) {
  const { url } = await api<{ url: string }>(`/v1/audio-files/${fileId}/download`)
  const a = document.createElement('a')
  a.href = url
  a.rel = 'noopener'
  document.body.appendChild(a)
  a.click()
  a.remove()
}

/** Pick a format; the worker writes it, re-opens it and checks it before it is offered. */
export function ExportPanel({ fileId }: { fileId: string }) {
  const [format, setFormat] = useState('wav24')
  const [job, setJob] = useState<Job | null>(null)
  const [done, setDone] = useState<{ id: string; label: string; v: Validation } | null>(null)
  const [error, setError] = useState<string | null>(null)
  const busy = !!job && ['queued', 'running'].includes(job.status)

  useEffect(() => {
    if (!busy) return
    const t = setInterval(async () => {
      const j = await api<Job>(`/v1/jobs/${job!.id}`)
      setJob(j)
      if (j.status === 'succeeded' && j.result) {
        setDone({ id: j.result.export_file_id, label: j.result.label, v: j.result.validation })
        void download(j.result.export_file_id).catch(() => setError('The export is ready but the download did not start.'))
      }
      if (j.status === 'failed') setError(j.error_message ?? 'Export failed.')
    }, 1000)
    return () => clearInterval(t)
  }, [busy, job])

  async function start() {
    setError(null)
    setDone(null)
    try {
      setJob(await api<Job>(`/v1/audio-files/${fileId}/exports`, { method: 'POST', body: JSON.stringify({ format }) }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Export failed to start.')
    }
  }

  return (
    <div className="flex flex-col gap-3">
      <div className="flex flex-wrap items-end gap-3">
        <label className="flex min-w-0 max-w-full flex-1 basis-56 flex-col gap-1 text-sm text-fg-muted">Format
          <select className="min-h-[40px] w-full rounded-lg border border-ink-500 bg-ink px-3 text-sm text-fg" value={format}
            onChange={(e) => setFormat(e.target.value)}>
            {FORMATS.map((f) => <option key={f.id} value={f.id}>{f.label} · {f.hint}</option>)}
          </select>
        </label>
        <Button onClick={() => void start()} disabled={busy}>{busy ? 'Exporting…' : 'Export and download'}</Button>
      </div>
      {busy && <div><Progress value={job!.progress} label="Export progress" /><p className="mt-1 text-xs text-fg-faint">{job!.stage}</p></div>}
      {error && <p className="text-sm text-red-300">{error}</p>}
      {done && (
        <div className="text-sm">
          <span className="font-semibold text-amber">{done.label} verified</span>
          <span className="text-fg-muted"> · re-opened and compared with the source · {fmt(done.v.export.integrated_lufs)} LUFS · true peak {fmt(done.v.export.true_peak_dbtp, 2)} dBTP · </span>
          <button className="underline hover:text-amber" onClick={() => void download(done.id)}>download again</button>
          {done.v.warnings.map((w, i) => <p key={i} className="mt-1 text-amber">{w}</p>)}
        </div>
      )}
    </div>
  )
}
