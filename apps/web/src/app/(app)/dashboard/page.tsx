import Link from 'next/link'
import { Card, CardHeader } from '@/components/ui/card'
import { getT } from '@/lib/i18n/server'
import { createClient } from '@/lib/supabase/server'
import { fmt, fmtDuration } from '@/lib/utils'

export const dynamic = 'force-dynamic'

export default async function Dashboard() {
  const t = getT()
  const supabase = createClient()
  const [{ data: projects, error }, { data: reports }] = await Promise.all([
    supabase.from('projects').select('id, name, genre, created_at, audio_files(count)').eq('status', 'active').order('created_at', { ascending: false }).limit(50),
    supabase.from('analysis_reports')
      .select('id, audio_file_id, integrated_lufs, true_peak_dbtp, loudness_range_lu, finding_count, created_at, audio_files(original_filename, duration_seconds)')
      .order('created_at', { ascending: false }).limit(8),
  ])

  return (
    <div className="flex flex-col gap-6">
      <div className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <div className="label">{t('Dashboard')}</div>
          <h1 className="mt-1 font-display text-3xl font-semibold">{t('Your projects')}</h1>
        </div>
        <Link href="/projects/new" className="rounded-lg bg-brand px-4 py-3 text-sm font-semibold text-ink hover:bg-[#6BE8B1]">+ {t('New project')}</Link>
      </div>

      {error && (
        <Card className="border-red-900 text-sm text-red-300">
          {t('Could not load projects: {error}. Check that the audiolab schema is migrated and exposed in Supabase.', { error: error.message })}
        </Card>
      )}

      <div className="grid gap-4 md:grid-cols-2">
        <Card>
          <CardHeader title={t('Projects')} hint={`${projects?.length ?? 0}`} />
          {projects && projects.length > 0 ? (
            <ul className="divide-y divide-ink-600">
              {projects.map((p) => (
                <li key={p.id}>
                  <Link href={`/projects/${p.id}`} className="flex items-center justify-between gap-3 py-3 hover:text-brand">
                    <span className="font-medium">{p.name}</span>
                    <span className="text-xs text-fg-faint">
                      {t('{n} files', { n: (p.audio_files as unknown as { count: number }[])?.[0]?.count ?? 0 })}
                    </span>
                  </Link>
                </li>
              ))}
            </ul>
          ) : (
            <p className="text-sm text-fg-muted">{t('No projects yet. Create one and upload a mix to get a full analysis report.')}</p>
          )}
        </Card>
        <Card>
          <CardHeader title={t('Latest analyses')} hint={t('measured')} />
          {reports && reports.length > 0 ? (
            <ul className="divide-y divide-ink-600">
              {reports.map((r) => {
                const f = r.audio_files as unknown as { original_filename: string; duration_seconds: number } | null
                return (
                  <li key={r.id}>
                    <Link href={`/files/${r.audio_file_id}`} className="flex items-center justify-between gap-3 py-3 hover:text-brand">
                      <span className="min-w-0">
                        <span className="block truncate font-medium">{f?.original_filename}</span>
                        <span className="text-xs text-fg-faint">{fmtDuration(f?.duration_seconds)} · {t(r.finding_count === 1 ? '{n} finding' : '{n} findings', { n: r.finding_count })}</span>
                      </span>
                      <span className="whitespace-nowrap font-mono text-sm text-brand">{fmt(r.integrated_lufs)} LUFS</span>
                    </Link>
                  </li>
                )
              })}
            </ul>
          ) : (
            <p className="text-sm text-fg-muted">{t('Analyses appear here once a file has been uploaded and measured.')}</p>
          )}
        </Card>
      </div>
    </div>
  )
}
