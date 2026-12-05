'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { DownloadButton } from '@/components/download-button'
import { ExportPanel } from '@/components/export-panel'
import { Card, CardHeader } from '@/components/ui/card'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile } from '@/lib/types'
import { cn, fmt, fmtBytes } from '@/lib/utils'

type Source = AudioFile & { projects: { name: string } | null }
type Exported = {
  id: string
  format: string
  bit_depth: number | null
  sample_rate: number
  integrated_lufs: number | null
  true_peak_dbtp: number | null
  validated: boolean
  created_at: string
  audio_files: { id: string; original_filename: string; size_bytes: number | null; status: string } | null
}

export default function ExportCenter() {
  const [sources, setSources] = useState<Source[] | null>(null)
  const [history, setHistory] = useState<Exported[] | null>(null)
  const [open, setOpen] = useState<string | null>(null)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    const supabase = createClient()
    ;(async () => {
      const [s, h] = await Promise.all([
        supabase.from('audio_files').select('*, projects(name)').eq('status', 'ready').in('role', ['master', 'render'])
          .order('created_at', { ascending: false }).limit(200),
        supabase.from('export_history')
          .select('id, format, bit_depth, sample_rate, integrated_lufs, true_peak_dbtp, validated, created_at, audio_files!export_history_render_file_id_owner_id_fkey(id, original_filename, size_bytes, status)')
          .order('created_at', { ascending: false }).limit(200),
      ])
      if (s.error || h.error) return setError((s.error ?? h.error)!.message)
      setSources((s.data as unknown as Source[]) ?? [])
      setHistory((h.data as unknown as Exported[]) ?? [])
    })()
  }, [])

  return (
    <div className="flex flex-col gap-5">
      <div>
        <div className="label">Export Center</div>
        <h1 className="mt-1 font-display text-3xl font-semibold">Export and download</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          WAV 24 or 16-bit (with dither), WAV 32-bit float, FLAC and MP3 320. Every export is re-opened and compared
          with its source (samples, length, loudness and true peak) before it is offered. Files are named
          &quot;souqsoundlab - your song&quot;.
        </p>
      </div>
      {error && <Card className="text-sm text-red-300">{error}</Card>}

      <Card>
        <CardHeader title="Masters and corrected renders" hint={sources ? `${sources.length}` : undefined} />
        {!sources ? <p className="text-sm text-fg-muted">Loading…</p> : sources.length === 0 ? (
          <p className="text-sm text-fg-muted">Nothing to export yet. Master a track in the <Link href="/mastering" className="text-amber underline">Mastering Studio</Link> or render a correction first.</p>
        ) : (
          <ul className="divide-y divide-ink-600">
            {sources.map((f) => (
              <li key={f.id} className="py-3">
                <div className="flex flex-wrap items-center justify-between gap-3">
                  <div className="min-w-0">
                    <Link href={`/files/${f.id}`} className="block truncate font-medium hover:text-amber">{f.original_filename}</Link>
                    <div className="text-xs text-fg-faint">{f.projects?.name ?? 'Project'} · {f.role === 'master' ? 'master' : 'corrected render'} · {new Date(f.created_at).toLocaleString()}</div>
                  </div>
                  <button onClick={() => setOpen(open === f.id ? null : f.id)} aria-expanded={open === f.id}
                    className={cn('min-h-[40px] rounded-lg border px-4 text-sm font-semibold',
                      open === f.id ? 'border-amber text-amber' : 'border-ink-500 hover:bg-ink-700')}>
                    {open === f.id ? 'Close' : 'Export'}
                  </button>
                </div>
                {open === f.id && <div className="mt-3"><ExportPanel fileId={f.id} /></div>}
              </li>
            ))}
          </ul>
        )}
      </Card>

      <Card>
        <CardHeader title="Export history" hint={history ? `${history.length}` : undefined} />
        {!history ? <p className="text-sm text-fg-muted">Loading…</p> : history.length === 0 ? (
          <p className="text-sm text-fg-muted">No exports yet.</p>
        ) : (
          <div className="overflow-x-auto">
            <table className="w-full text-sm">
              <thead className="text-left text-xs text-fg-faint">
                <tr><th className="py-2 pr-3 font-normal">File</th><th className="pr-3 font-normal">Format</th><th className="pr-3 text-right font-normal">Loudness</th>
                  <th className="pr-3 text-right font-normal">True peak</th><th className="pr-3 text-right font-normal">Size</th><th className="pr-3 font-normal">Checked</th><th /></tr>
              </thead>
              <tbody className="divide-y divide-ink-600">
                {history.map((h) => (
                  <tr key={h.id}>
                    <td className="max-w-[320px] truncate py-2 pr-3">{h.audio_files?.original_filename ?? 'Deleted file'}</td>
                    <td className="pr-3 font-mono text-xs">{h.format.toUpperCase()} {h.bit_depth ? `${h.bit_depth}-bit` : '320k'} · {h.sample_rate / 1000} kHz</td>
                    <td className="pr-3 text-right font-mono text-xs">{fmt(h.integrated_lufs)} LUFS</td>
                    <td className="pr-3 text-right font-mono text-xs">{fmt(h.true_peak_dbtp, 2)} dBTP</td>
                    <td className="pr-3 text-right font-mono text-xs">{fmtBytes(h.audio_files?.size_bytes)}</td>
                    <td className={cn('pr-3', h.validated ? 'text-fg-muted' : 'text-red-300')}>{h.validated ? '✓ verified' : '✗'}</td>
                    <td className="text-right">{h.audio_files?.status === 'ready' && <DownloadButton fileId={h.audio_files.id} label="Download" />}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </Card>
    </div>
  )
}
