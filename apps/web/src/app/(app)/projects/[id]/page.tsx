'use client'
import { useParams } from 'next/navigation'
import Link from 'next/link'
import { useCallback, useEffect, useState } from 'react'
import { Card, CardHeader } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { MaskingCheck } from '@/components/doctor/masking-check'
import { Uploader } from '@/components/uploader'
import { useT } from '@/lib/i18n/client'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile, Job, Project } from '@/lib/types'
import { fmtBytes, fmtDuration } from '@/lib/utils'

type Row = AudioFile & { processing_jobs: Job[] }

export default function ProjectPage() {
  const params = useParams<{ id: string }>()
  const t = useT()
  const [project, setProject] = useState<Project | null>(null)
  const [files, setFiles] = useState<Row[]>([])
  const [error, setError] = useState<string | null>(null)

  const load = useCallback(async () => {
    const supabase = createClient()
    const [p, f] = await Promise.all([
      supabase.from('projects').select('*').eq('id', params.id).maybeSingle(),
      supabase.from('audio_files')
        .select('*, processing_jobs(id, status, stage, progress, error_code, error_message, created_at)')
        .eq('project_id', params.id).in('role', ['original', 'render', 'master']).neq('status', 'awaiting_upload')
        .eq('processing_jobs.kind', 'analysis')
        .order('created_at', { ascending: false })
        .order('created_at', { referencedTable: 'processing_jobs', ascending: false }),
    ])
    if (p.error || f.error) setError((p.error ?? f.error)!.message)
    setProject(p.data as Project | null)
    setFiles((f.data as Row[]) ?? [])
  }, [params.id])

  useEffect(() => { void load() }, [load])

  // poll while any job is still running
  const active = files.some((f) => ['queued', 'running'].includes(f.processing_jobs?.[0]?.status ?? ''))
  useEffect(() => {
    if (!active) return
    const timer = setInterval(() => void load(), 1500)
    return () => clearInterval(timer)
  }, [active, load])

  if (error) return <Card className="text-sm text-red-300">{error}</Card>
  if (!project) return <p className="text-fg-muted">{t('Loading…')}</p>

  return (
    <div className="flex flex-col gap-6">
      <div>
        <Link href="/dashboard" className="label hover:text-brand"><span className="rtl:hidden">←</span><span className="ltr:hidden">→</span> {t('Projects')}</Link>
        <h1 className="mt-1 font-display text-3xl font-semibold">{project.name}</h1>
        {project.genre && <div className="mt-1 text-sm text-fg-muted">{project.genre}</div>}
      </div>
      <Uploader projectId={project.id} onUploaded={load} />
      <Card>
        <CardHeader title={t('Files')} hint={`${files.length}`} />
        {files.length === 0 && <p className="text-sm text-fg-muted">{t('No files yet.')}</p>}
        <ul className="divide-y divide-ink-600">
          {files.map((f) => {
            const job = f.processing_jobs?.[0]
            return (
              <li key={f.id} className="flex flex-col gap-2 py-3">
                <div className="flex flex-wrap items-center justify-between gap-3">
                  <div className="min-w-0">
                    {job?.status === 'succeeded'
                      ? <Link href={`/files/${f.id}`} className="font-medium hover:text-brand">{f.original_filename}</Link>
                      : <span className="font-medium">{f.original_filename}</span>}
                    <div className="text-xs text-fg-faint">
                      {f.role === 'render' && `${t('processed')} · `}{f.role === 'master' && `${t('master')} · `}{f.status === 'rejected' ? t('rejected')
                        : <span className="font-mono">{`${f.format?.toUpperCase()} · ${f.bit_depth ? `${f.bit_depth}-bit · ` : ''}${(f.sample_rate ?? 0) / 1000} kHz · ${f.channels === 1 ? 'mono' : 'stereo'} · ${fmtDuration(f.duration_seconds)} · ${fmtBytes(f.size_bytes)}`}</span>}
                    </div>
                  </div>
                  <span className={`text-sm ${job?.status === 'failed' || f.status === 'rejected' ? 'text-red-300' : job?.status === 'succeeded' ? 'text-brand' : 'text-fg-muted'}`}>
                    {f.status === 'rejected' ? t('Rejected')
                      : !job ? '—'
                      : job.status === 'succeeded' ? t('Analysis ready')
                      : job.status === 'failed' ? t('Analysis failed')
                      : job.status === 'queued' ? t('Waiting for worker') : t('Working: {stage}', { stage: t(job.stage ?? '') })}
                  </span>
                </div>
                {job && ['queued', 'running'].includes(job.status) && <Progress value={job.progress} label={t('Analysis progress')} />}
                {f.status === 'rejected' && <p className="text-sm text-red-300">{f.rejection_message}</p>}
                {job?.status === 'failed' && <p className="text-sm text-red-300">{job.error_message}</p>}
              </li>
            )
          })}
        </ul>
      </Card>
      <Card>
        <CardHeader title={t('Masking check')} hint={t('two parts of a song')} />
        <MaskingCheck files={files.filter((f) => f.status === 'ready' && f.processing_jobs?.some((j) => j.status === 'succeeded'))} />
      </Card>
    </div>
  )
}
