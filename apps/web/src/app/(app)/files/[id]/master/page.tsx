'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { CompareView } from '@/components/compare-view'
import { ChainEditor } from '@/components/correct/chain-editor'
import { DownloadButton } from '@/components/download-button'
import { ExportPanel } from '@/components/export-panel'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Progress } from '@/components/ui/progress'
import { api, ApiError } from '@/lib/api'
import { createClient } from '@/lib/supabase/client'
import type { AudioFile, ChainModule, Job, MasterProfile, MasterResult, ModuleSpec, Report } from '@/lib/types'
import { cn, fmt } from '@/lib/utils'

type Profiles = { builtin: MasterProfile[]; mine: MasterProfile[] }
const key = (p: MasterProfile) => p.slug ?? p.id ?? p.name

function Number_({ label, value, min, max, step, unit, onChange }: {
  label: string; value: number; min: number; max: number; step: number; unit: string; onChange: (v: number) => void
}) {
  const id = useId()
  const clamp = (v: number) => Math.min(max, Math.max(min, v))
  return (
    <div className="grid grid-cols-[150px_minmax(0,1fr)_110px] items-center gap-3 text-sm">
      <label htmlFor={id} className="text-fg-muted">{label}</label>
      <input type="range" aria-label={label} className="accent-brand" min={min} max={max} step={step} value={value}
        onChange={(e) => onChange(clamp(Number(e.target.value)))} />
      <div className="flex items-center gap-1">
        <input id={id} type="number" min={min} max={max} step={step} value={value}
          className="w-full rounded border border-ink-500 bg-ink px-2 py-1 text-right font-mono text-xs"
          onChange={(e) => { const v = Number(e.target.value); if (Number.isFinite(v)) onChange(clamp(v)) }} />
        <span className="w-10 text-[11px] text-fg-faint">{unit}</span>
      </div>
    </div>
  )
}

export default function MasterPage({ params }: { params: { id: string } }) {
  const [file, setFile] = useState<AudioFile | null>(null)
  const [report, setReport] = useState<Report | null>(null)
  const [specs, setSpecs] = useState<ModuleSpec[]>([])
  const [profiles, setProfiles] = useState<Profiles | null>(null)
  const [picked, setPicked] = useState<MasterProfile | null>(null)
  const [target, setTarget] = useState(-14)
  const [ceiling, setCeiling] = useState(-1)
  const [release, setRelease] = useState(80)
  const [chain, setChain] = useState<ChainModule[]>([])
  const [saveName, setSaveName] = useState('')
  const [job, setJob] = useState<Job | null>(null)
  const [result, setResult] = useState<MasterResult | null>(null)
  const [masters, setMasters] = useState<AudioFile[]>([])
  const [error, setError] = useState<string | null>(null)
  const busy = !!job && ['queued', 'running'].includes(job.status)

  function apply(p: MasterProfile) {
    setPicked(p)
    setTarget(p.target_lufs)
    setCeiling(p.ceiling_dbtp)
    setRelease(p.limiter_release_ms)
    setChain(p.chain.map((m) => ({ ...m, bypass: !!m.bypass })))
  }

  async function loadMasters() {
    const { data } = await createClient().from('audio_files').select('*').eq('parent_file_id', params.id)
      .eq('role', 'master').eq('status', 'ready').order('created_at', { ascending: false })
    setMasters((data as AudioFile[]) ?? [])
  }

  useEffect(() => {
    const supabase = createClient()
    ;(async () => {
      try {
        const [f, r, m, p] = await Promise.all([
          supabase.from('audio_files').select('*').eq('id', params.id).maybeSingle(),
          supabase.from('analysis_reports').select('report').eq('audio_file_id', params.id)
            .order('created_at', { ascending: false }).limit(1).maybeSingle(),
          api<{ modules: ModuleSpec[] }>('/v1/modules'),
          api<Profiles>('/v1/mastering/profiles'),
        ])
        if (!f.data) return setError('File not found.')
        setFile(f.data as AudioFile)
        setReport((r.data?.report as Report | undefined) ?? null)
        // the final limiter belongs to mastering, so it is not offered in the chain
        setSpecs(m.modules.filter((x) => x.type !== 'limiter'))
        setProfiles(p)
        const base = p.builtin.find((x) => x.slug === 'streaming') ?? p.builtin[0]
        // coming from the Reference Studio: its EQ moves after the streaming chain, its loudness as target
        const raw = sessionStorage.getItem('souqlab:master-preset')
        const preset = raw ? JSON.parse(raw) : null
        if (preset?.fileId === params.id) {
          sessionStorage.removeItem('souqlab:master-preset')
          apply({ ...base, slug: undefined, name: preset.name, note: 'From the Reference Studio',
            target_lufs: Math.min(-5, Math.max(-30, preset.target_lufs)), chain: [...base.chain, ...preset.chain] })
        } else {
          apply(base)
        }
        void loadMasters()
      } catch (e) {
        setError(e instanceof ApiError ? e.message : 'Could not load this file.')
      }
    })()
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params.id])

  useEffect(() => {
    if (!busy) return
    const t = setInterval(async () => {
      const j = await api<Job>(`/v1/jobs/${job!.id}`)
      setJob(j)
      if (j.status === 'succeeded' && j.result) { setResult(j.result as MasterResult); void loadMasters() }
      if (j.status === 'failed') setError(j.error_message ?? 'Mastering failed.')
    }, 1500)
    return () => clearInterval(t)
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [busy, job])

  async function run() {
    setError(null)
    setResult(null)
    try {
      setJob(await api<Job>(`/v1/audio-files/${params.id}/master`, {
        method: 'POST',
        body: JSON.stringify({
          profile: picked?.slug ?? picked?.id ?? null, profile_name: picked?.name ?? 'Custom',
          target_lufs: target, ceiling_dbtp: ceiling, limiter_release_ms: release, chain,
        }),
      }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Mastering failed to start.')
    }
  }

  async function saveProfile() {
    if (!saveName.trim()) return
    try {
      const p = await api<MasterProfile>('/v1/mastering/profiles', {
        method: 'POST',
        body: JSON.stringify({ name: saveName.trim(), based_on: picked?.slug ?? picked?.based_on ?? null,
          target_lufs: target, ceiling_dbtp: ceiling, limiter_release_ms: release, chain }),
      })
      setProfiles((x) => (x ? { ...x, mine: [p, ...x.mine] } : x))
      setPicked(p)
      setSaveName('')
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Could not save the profile.')
    }
  }

  async function deleteProfile(p: MasterProfile) {
    try {
      await api(`/v1/mastering/profiles/${p.id}`, { method: 'DELETE' })
      setProfiles((x) => (x ? { ...x, mine: x.mine.filter((m) => m.id !== p.id) } : x))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Could not delete the profile.')
    }
  }

  if (error && !file) return <Card className="text-sm text-red-300">{error}</Card>
  if (!file || !profiles) return <p className="text-fg-muted">Loading…</p>
  const inLufs = report?.loudness.integrated_lufs ?? null

  return (
    <div className="flex flex-col gap-5">
      <div>
        <Link href={`/files/${file.id}`} className="label hover:text-brand">← {file.original_filename}</Link>
        <h1 className="mt-1 font-display text-3xl font-semibold">Mastering Studio</h1>
        <p className="mt-1 text-sm text-fg-muted">
          Now {fmt(inLufs)} LUFS integrated, true peak {fmt(report?.peaks.true_peak_dbtp, 2)} dBTP.
          {file.role === 'original' && ' If you corrected this mix, master the corrected render instead.'}
        </p>
      </div>

      <Card>
        <CardHeader title="1. Start from a profile" hint="starting points, every value can be changed" />
        <div className="grid gap-3 sm:grid-cols-2 xl:grid-cols-4">
          {[...(picked && !picked.slug && !picked.id ? [picked] : []), ...profiles.mine, ...profiles.builtin].map((p) => (
            <div key={key(p)} className={cn('flex flex-col rounded-lg border p-3 text-left',
              picked && key(picked) === key(p) ? 'border-brand bg-brand/10' : 'border-ink-500')}>
              <button onClick={() => apply(p)} className="flex-1 text-left" aria-pressed={!!picked && key(picked) === key(p)}>
                <div className="flex items-baseline justify-between gap-2">
                  <span className="font-semibold">{p.name}</span>
                  <span className="font-mono text-xs text-brand">{fmt(p.target_lufs)} LUFS</span>
                </div>
                <p className="mt-1 text-xs text-fg-muted">{p.note ?? (p.id ? 'Your profile' : '')}</p>
              </button>
              {p.id && <button onClick={() => void deleteProfile(p)} className="mt-2 self-start text-xs text-fg-faint underline hover:text-red-300">Delete</button>}
            </div>
          ))}
        </div>
      </Card>

      <div className="grid gap-5 xl:grid-cols-[minmax(0,2fr)_minmax(0,3fr)]">
        <Card>
          <CardHeader title="2. Loudness and limiter" />
          <div className="flex flex-col gap-3">
            <Number_ label="Target loudness" value={target} min={-30} max={-5} step={0.5} unit="LUFS" onChange={setTarget} />
            <Number_ label="True-peak ceiling" value={ceiling} min={-6} max={0} step={0.1} unit="dBTP" onChange={setCeiling} />
            <Number_ label="Limiter release" value={release} min={5} max={1000} step={5} unit="ms" onChange={setRelease} />
            <p className="text-xs text-fg-faint">
              Streaming services play music at about -14 LUFS (Apple Music about -16) and turn louder masters down.
              A ceiling of -1 dBTP leaves room for MP3 and AAC encoding.
            </p>
            <div className="mt-2 flex flex-wrap items-end gap-2">
              <label className="flex min-w-0 flex-1 flex-col gap-1 text-sm text-fg-muted">Save these settings as a profile
                <Input value={saveName} placeholder="Profile name" maxLength={120} onChange={(e) => setSaveName(e.target.value)} />
              </label>
              <Button variant="outline" onClick={() => void saveProfile()} disabled={!saveName.trim()}>Save</Button>
            </div>
          </div>
        </Card>
        <Card>
          <CardHeader title="3. Processing before the limiter" hint={`${chain.length} module${chain.length === 1 ? '' : 's'}`} />
          <ChainEditor chain={chain} specs={specs} onChange={setChain} />
        </Card>
      </div>

      <Card>
        <CardHeader title="4. Master" hint="whole track" />
        <div className="flex flex-wrap items-center gap-3">
          <Button onClick={() => void run()} disabled={busy}>{busy ? 'Mastering…' : `Master to ${fmt(target)} LUFS`}</Button>
          <span className="text-sm text-fg-muted">
            {picked?.name ?? 'Custom'} · ceiling {fmt(ceiling)} dBTP. The original is never changed: the master is a new file.
          </span>
        </div>
        {busy && <div className="mt-3"><Progress value={job!.progress} label="Mastering progress" /><p className="mt-1 text-xs text-fg-faint">{job!.stage}</p></div>}
        {error && <p className="mt-3 text-sm text-red-300">{error}</p>}
        {result && <MasterSummary r={result} sourceId={file.id} sourceLufs={inLufs} />}
      </Card>

      {masters.length > 0 && (
        <Card>
          <CardHeader title="Masters of this file" hint={`${masters.length}`} />
          <ul className="divide-y divide-ink-600">
            {masters.map((m) => (
              <li key={m.id} className="flex flex-wrap items-center justify-between gap-3 py-2 text-sm">
                <Link href={`/files/${m.id}`} className="min-w-0 truncate hover:text-brand">{m.original_filename}</Link>
                <span className="flex items-center gap-3">
                  <span className="font-mono text-xs text-fg-faint">{new Date(m.created_at).toLocaleString()}</span>
                  <DownloadButton fileId={m.id} label="Download" />
                </span>
              </li>
            ))}
          </ul>
        </Card>
      )}
    </div>
  )
}

function Stat({ label, value, sub, ok }: { label: string; value: string; sub: string; ok?: boolean }) {
  return (
    <div className="rounded-lg border border-ink-500 p-3">
      <div className="label">{label}</div>
      <div className={cn('mt-1 font-mono text-2xl', ok === false ? 'text-red-300' : 'text-fg')}>{value}</div>
      <div className="text-xs text-fg-faint">{sub}</div>
    </div>
  )
}

function MasterSummary({ r, sourceId, sourceLufs }: { r: MasterResult; sourceId: string; sourceLufs: number | null }) {
  const m = r.master
  const checks: [string, boolean][] = [
    ['Target reached (within 0.1 LU)', m.checks.target_reached],
    ['True peak under the ceiling', m.checks.true_peak_under_ceiling],
    ['Stored file matches the master exactly', r.validation.stored_bit_exact],
    ['Analyser agrees on the loudness', r.validation.analysis_agrees_lufs],
    ['Analyser agrees on the true peak', r.validation.analysis_true_peak_under_ceiling],
    ['Same length, channels and sample rate', r.validation.same_length && r.validation.same_channels && r.validation.same_sample_rate],
  ]
  return (
    <div className="mt-5 flex flex-col gap-5">
      <div className="flex flex-wrap items-center gap-3">
        <span className={cn('text-sm font-semibold', m.passed ? 'text-brand' : 'text-red-300')}>
          {m.passed ? 'Master measured and validated' : 'Master saved, but not every check passed'}
        </span>
        <DownloadButton fileId={r.master_file_id} primary label="Download WAV (32-bit float)" />
        <Link href={`/files/${r.master_file_id}`} className="text-sm underline hover:text-brand">Open the master</Link>
      </div>
      <div className="grid gap-3 sm:grid-cols-2 lg:grid-cols-4">
        <Stat label="Integrated loudness" value={`${fmt(m.achieved_lufs, 1)} LUFS`} sub={`target ${fmt(m.target_lufs, 1)}, mix was ${fmt(m.input_lufs, 1)}`} ok={m.checks.target_reached} />
        <Stat label="True peak" value={`${fmt(m.true_peak_dbtp, 2)} dBTP`} sub={`ceiling ${fmt(m.ceiling_dbtp, 1)}`} ok={m.checks.true_peak_under_ceiling} />
        <Stat label="Limiter gain reduction" value={`${fmt(m.limiter.max_gain_reduction_db, 1)} dB`}
          sub={`max · ${fmt(m.limiter.mean_gain_reduction_db, 1)} dB average · over 1 dB ${Math.round(m.limiter.share_over_1db * 100)}% of the time`} />
        <Stat label="Loudness range" value={`${fmt(m.loudness_range_lu, 1)} LU`} sub={`found in ${m.iterations.length} measured pass${m.iterations.length > 1 ? 'es' : ''}`} />
      </div>
      {m.warnings.map((w, i) => <p key={i} className="text-sm text-brand">{w}</p>)}
      <ul className="grid gap-1 text-sm sm:grid-cols-2">
        {checks.map(([k, ok]) => <li key={k} className={ok ? 'text-fg-muted' : 'text-red-300'}>{ok ? '✓' : '✗'} {k}</li>)}
      </ul>
      <div className="grid gap-5 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
        <div>
          <div className="label mb-2">Before / after, whole track</div>
          <CompareView originalId={sourceId} processedId={r.master_file_id} originalLufs={sourceLufs} processedLufs={m.achieved_lufs} />
          <p className="mt-2 text-xs text-fg-faint">
            Keep loudness matching on to judge the master: louder almost always sounds better at first, even when it is not.
          </p>
        </div>
        <div>
          <div className="label mb-2">Download in another format</div>
          <ExportPanel fileId={r.master_file_id} />
        </div>
      </div>
    </div>
  )
}
