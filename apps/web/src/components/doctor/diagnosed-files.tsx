'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { Card } from '@/components/ui/card'
import { createClient } from '@/lib/supabase/client'
import type { Severity } from '@/lib/types'

type Row = {
  id: string
  created_at: string
  audio_file_id: string
  audio_files: { original_filename: string; role: string; project_id: string } | null
  mix_recommendations: { severity: Severity; status: string }[]
}

/** Latest diagnosed report per file, newest first. */
export function DiagnosedFiles({ target }: { target: 'file' | 'correct' }) {
  const linkTo = (id: string) => (target === 'correct' ? `/files/${id}/correct` : `/files/${id}`)
  const [rows, setRows] = useState<Row[] | null>(null)
  const [error, setError] = useState<string | null>(null)
  useEffect(() => {
    ;(async () => {
      const { data, error } = await createClient().from('analysis_reports')
        .select('id, created_at, audio_file_id, audio_files(original_filename, role, project_id), mix_recommendations(severity, status)')
        .not('diagnosis', 'is', null).order('created_at', { ascending: false }).limit(200)
      if (error) return setError(error.message)
      const seen = new Set<string>()
      setRows(((data as unknown as Row[]) ?? []).filter((r) => (seen.has(r.audio_file_id) ? false : (seen.add(r.audio_file_id), true))))
    })()
  }, [])
  if (error) return <Card className="text-sm text-red-300">{error}</Card>
  if (!rows) return <p className="text-fg-muted">Loading…</p>
  if (rows.length === 0) {
    return (
      <Card className="text-sm text-fg-muted">
        No diagnosed files yet. Upload a mix in a project; files analysed before Mix Doctor existed get a
        &quot;Run Mix Doctor&quot; button on their page.
      </Card>
    )
  }
  return (
    <Card>
      <ul className="divide-y divide-ink-600">
        {rows.map((r) => {
          const open = r.mix_recommendations.filter((m) => m.status !== 'dismissed')
          const high = open.filter((m) => m.severity === 'high' || m.severity === 'medium').length
          return (
            <li key={r.id} className="flex flex-wrap items-center justify-between gap-3 py-3">
              <div className="min-w-0">
                <Link href={linkTo(r.audio_file_id)} className="font-medium hover:text-amber">{r.audio_files?.original_filename ?? 'File'}</Link>
                <div className="text-xs text-fg-faint">{r.audio_files?.role === 'render' ? 'processed render · ' : ''}analysed {new Date(r.created_at).toLocaleString()}</div>
              </div>
              <span className="text-sm text-fg-muted">
                {open.length === 0 ? 'Nothing to correct' : `${open.length} issue${open.length > 1 ? 's' : ''}${high ? `, ${high} medium or high` : ''}`}
              </span>
            </li>
          )
        })}
      </ul>
    </Card>
  )
}
