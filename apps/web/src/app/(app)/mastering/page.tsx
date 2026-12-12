'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { Card } from '@/components/ui/card'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile } from '@/lib/types'
import { fmtDuration } from '@/lib/utils'
import { ToolHero } from '@/components/studio/tool-hero'

type Row = AudioFile & { projects: { name: string } | null }

const ROLE: Record<string, string> = { original: tk('original'), render: tk('corrected render'), master: tk('master') }

export default function MasteringPage() {
  const { t } = useI18n()
  const [rows, setRows] = useState<Row[] | null>(null)
  const [error, setError] = useState<string | null>(null)
  useEffect(() => {
    ;(async () => {
      const { data, error } = await createClient().from('audio_files').select('*, projects(name)')
        .eq('status', 'ready').in('role', ['original', 'render', 'master'])
        .order('created_at', { ascending: false }).limit(200)
      if (error) return setError(error.message)
      setRows((data as unknown as Row[]) ?? [])
    })()
  }, [])
  return (
    <div className="flex flex-col gap-5">
      <ToolHero art="master" tag={t('Mastering Studio')} title={t('Master a track')}>
        {t('Pick a file, start from a genre profile and adjust it: EQ, glue compression, width, mono bass, then a true-peak limiter. The gain into the limiter is searched until the master measures your loudness target, and the result is measured again (loudness, true peak, gain reduction) before you listen or download. Master the corrected render when you made one.')}
      </ToolHero>
      {error && <Card className="text-sm text-red-300">{error}</Card>}
      {!rows && !error && <p className="text-fg-muted">{t('Loading…')}</p>}
      {rows && rows.length === 0 && <Card className="text-sm text-fg-muted">{t('No files yet. Upload a mix in a project first.')}</Card>}
      {rows && rows.length > 0 && (
        <Card>
          <ul className="divide-y divide-ink-600">
            {rows.map((r) => (
              <li key={r.id} className="flex flex-wrap items-center justify-between gap-3 py-3">
                <div className="min-w-0">
                  <div className="truncate font-medium">{r.original_filename}</div>
                  <div className="text-xs text-fg-faint">
                    {r.projects?.name ?? t('Project')} · {t(ROLE[r.role ?? 'original'])} · {fmtDuration(r.duration_seconds)}
                  </div>
                </div>
                <Link href={`/files/${r.id}/master`}
                  className="inline-flex min-h-[40px] items-center rounded-lg border border-brand px-4 text-sm font-semibold text-brand hover:bg-brand/10">
                  {t('Master')}
                </Link>
              </li>
            ))}
          </ul>
        </Card>
      )}
    </div>
  )
}
