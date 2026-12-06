'use client'
import { Download, Trash2 } from 'lucide-react'
import { useCallback, useEffect, useState } from 'react'
import { CartesianGrid, Legend, Line, LineChart, ReferenceArea, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Uploader } from '@/components/uploader'
import { API, api, ApiError, downloadFromApi } from '@/lib/api'
import { onMonitoringChange, readMonitoring, saveMonitoring, type Monitoring, type RoomFilter } from '@/lib/monitoring'
import type { Job } from '@/lib/types'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { cn, fmt } from '@/lib/utils'

type Summary = {
  id: string; name: string; created_at: string; mode: 'sweep' | 'impulse' | null; channels: string[]
  resonances: number; filters: number; warnings: string[]
}
type Channel = {
  snr_db: number; response_db: number[]; corrected_db: number[]
  resonances: { freq_hz: number; level_db: number; prominence_db: number; q: number }[]
  dips: { freq_hz: number; level_db: number; depth_db: number }[]
  filters: RoomFilter[]
  decay_s: Record<string, number | null>
  stats: { max_peak_db: number; max_peak_after_db: number; spread_db: number; spread_after_db: number }
}
type Profile = Summary & {
  response: { mode: string; freqs_hz: number[]; band_hz: [number, number]; reference: string; smoothing: string; warnings: string[]; channels: Record<string, Channel> }
  correction: { channels: Record<string, RoomFilter[]> }
}
type PendingJob = Job & { name: string | null }

const CH: Record<string, { label: string; color: string }> = {
  L: { label: tk('Left'), color: '#3DDC97' },
  R: { label: tk('Right'), color: '#7FB2FF' },
  M: { label: tk('Measured'), color: '#3DDC97' },
}
const WARN: Record<string, string> = {
  clipping: tk('The recording clipped. Lower the speaker or microphone input level and measure again.'),
  low_level: tk('The recording is very quiet. Raise the microphone input level so the sweep peaks around -12 dBFS.'),
  noisy: tk('Background noise is high for part of the measurement. Measure again in a quieter moment for cleaner results.'),
  one_speaker: tk('Only one speaker was found in the recording. Record the whole file, left and right sweeps.'),
}
const FREQ_TICKS = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
const hz = (f: number) => (f >= 1000 ? `${f / 1000}k` : `${f}`)

export default function RoomPage() {
  const { t } = useI18n()
  const [profiles, setProfiles] = useState<Summary[] | null>(null)
  const [jobs, setJobs] = useState<PendingJob[]>([])
  const [selected, setSelected] = useState<string | null>(null)
  const [error, setError] = useState<string | null>(null)

  const load = useCallback(async () => {
    try {
      const r = await api<{ profiles: Summary[]; jobs: PendingJob[] }>('/v1/room/profiles')
      setProfiles(r.profiles)
      setJobs(r.jobs)
      setSelected((s) => (s && r.profiles.some((p) => p.id === s) ? s : r.profiles[0]?.id ?? null))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Could not load your room profiles.'))
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])
  useEffect(() => { void load() }, [load])
  const busy = jobs.some((j) => j.status === 'queued' || j.status === 'running')
  useEffect(() => {
    if (!busy) return
    const timer = setInterval(() => void load(), 2000)
    return () => clearInterval(timer)
  }, [busy, load])

  return (
    <div className="flex flex-col gap-5">
      <div>
        <div className="label">{t('Room Calibration')}</div>
        <h1 className="mt-1 font-display text-3xl font-semibold">{t('Measure your room')}</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          {t('Record a test sweep at your listening position. The Lab finds the room’s resonances, its decay time and the dips you should fix by moving things, and builds a correction for your monitoring. The correction only changes what you hear while listening: renders, masters and exports are never touched.')}
        </p>
      </div>

      <div className="grid gap-4 lg:grid-cols-2">
        <Card>
          <CardHeader title={t('1. Record the sweep')} />
          <ol className="flex list-decimal flex-col gap-2 ps-5 text-sm text-fg-muted">
            <li>{t('Download the measurement file and import it into your DAW at 48 kHz.')}</li>
            <li>{t('Place a measurement microphone (omni, like a UMIK-1 or ECM8000) where your head is when you mix, at ear height.')}</li>
            <li>{t('Turn off any room correction or EQ on your monitors. Set them to your usual mixing level.')}</li>
            <li>{t('Play the whole file and record the microphone on a mono track. The left speaker sweeps first, then the right.')}</li>
            <li>{t('Export the recording as WAV or FLAC, from the start of the playback to its end, and upload it here.')}</li>
          </ol>
          <a href={`${API}/v1/room/sweep.wav`} download
            className="mt-4 inline-flex min-h-[40px] items-center gap-2 rounded-lg bg-brand px-4 text-sm font-semibold text-ink hover:bg-[#6BE8B1]">
            <Download size={16} />{t('Download the sweep (WAV, 25 s)')}
          </a>
          <p className="mt-3 text-xs text-fg-faint">{t('Already measured with REW? Export the impulse response as WAV and upload it instead.')}</p>
        </Card>
        <div className="flex flex-col gap-3">
          <Uploader projectId={null} role="room_measurement" onUploaded={() => void load()} />
          {jobs.map((j) => (
            <Card key={j.id} className="flex items-center justify-between gap-3 py-3 text-sm">
              <span className="truncate">{j.name ?? t('Measurement')}</span>
              {j.status === 'failed'
                ? <span role="alert" className="text-red-300">{j.error_message}</span>
                : <span className="text-fg-muted">{t(j.stage ?? 'queued')}…</span>}
            </Card>
          ))}
        </div>
      </div>

      {error && <Card className="text-sm text-red-300">{error}</Card>}
      {profiles && profiles.length > 0 && (
        <div className="flex flex-wrap items-center gap-2">
          <span className="label me-1">{t('Your rooms')}</span>
          {profiles.map((p) => (
            <button key={p.id} onClick={() => setSelected(p.id)} aria-pressed={selected === p.id}
              className={cn('min-h-[36px] rounded-lg border px-3 text-sm',
                selected === p.id ? 'border-brand bg-brand-deep text-brand' : 'border-ink-500 text-fg-muted hover:text-fg')}>
              {p.name}
            </button>
          ))}
        </div>
      )}
      {selected && <ProfileView key={selected} id={selected} onDeleted={() => void load()} />}
    </div>
  )
}

function ProfileView({ id, onDeleted }: { id: string; onDeleted: () => void }) {
  const { t } = useI18n()
  const [p, setP] = useState<Profile | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [mon, setMon] = useState<Monitoring | null>(null)
  const [confirmDelete, setConfirmDelete] = useState(false)

  useEffect(() => {
    api<Profile>(`/v1/room/profiles/${id}`).then(setP).catch((e) => setError(e instanceof ApiError ? e.message : t('Could not load this room.')))
    setMon(readMonitoring())
    return onMonitoringChange(() => setMon(readMonitoring()))
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [id])

  if (error) return <Card className="text-sm text-red-300">{error}</Card>
  if (!p) return <p className="text-fg-muted">{t('Loading…')}</p>
  const r = p.response
  const names = Object.keys(r.channels)
  const active = mon?.profileId === p.id && mon.enabled
  const filterCount = names.reduce((n, c) => n + r.channels[c].filters.length, 0)

  function use(on: boolean) {
    if (!p) return
    saveMonitoring(on ? { profileId: p.id, name: p.name, enabled: true, channels: p.correction.channels } : mon ? { ...mon, enabled: false } : null)
  }

  async function remove() {
    try {
      await api(`/v1/room/profiles/${id}`, { method: 'DELETE' })
      if (mon?.profileId === id) saveMonitoring(null)
      onDeleted()
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Could not delete this room.'))
    }
  }

  return (
    <div className="flex flex-col gap-4">
      {r.warnings.filter((w) => WARN[w]).map((w) => (
        <Card key={w} role="alert" className="border-warn text-sm text-warn">{t(WARN[w])}</Card>
      ))}

      <Card>
        <CardHeader title={t('Frequency response at your listening position')} hint={r.mode === 'impulse' ? t('from an impulse response') : t('sweep measurement')} />
        <ResponseChart profile={p} />
        <p className="mt-2 text-xs text-fg-faint">
          {t('0 dB is the average level from 300 Hz to 3 kHz.')} {t(r.smoothing)}. {t('The shaded band is where the correction works.')}{' '}
          {t('Signal to noise: {list}.', { list: names.map((c) => `${t(CH[c].label)} ${fmt(r.channels[c].snr_db, 0)} dB`).join(', ') })}
        </p>
      </Card>

      <Card>
        <CardHeader title={t('Monitoring correction')} hint={t(filterCount === 1 ? '{n} filter, cuts only' : '{n} filters, cuts only', { n: filterCount })} />
        {filterCount === 0
          ? <p className="text-sm text-fg-muted">{t('No resonance stands out by more than 2 dB below 300 Hz: this room needs no correction.')}</p>
          : (
            <div className="grid gap-4 md:grid-cols-2">
              {names.map((c) => (
                <div key={c}>
                  <div className="label mb-2">{t(CH[c].label)}</div>
                  <table className="w-full text-sm">
                    <thead><tr className="text-start text-xs text-fg-faint"><th className="py-1 text-start font-normal">{t('Frequency')}</th><th className="text-start font-normal">{t('Gain')}</th><th className="text-start font-normal">Q</th></tr></thead>
                    <tbody>
                      {r.channels[c].filters.map((f, i) => (
                        <tr key={i} className="border-t border-ink-700"><td className="py-1.5 font-mono">{fmt(f.freq_hz, 1)} Hz</td><td className="font-mono">{fmt(f.gain_db, 1)} dB</td><td className="font-mono">{fmt(f.q, 2)}</td></tr>
                      ))}
                    </tbody>
                  </table>
                  <p className="mt-2 text-xs text-fg-faint">
                    {t('Strongest peak {before} dB, {after} dB after correction.', { before: fmt(r.channels[c].stats.max_peak_db, 1), after: fmt(r.channels[c].stats.max_peak_after_db, 1) })}
                  </p>
                </div>
              ))}
            </div>
          )}
        <div className="mt-4 flex flex-wrap items-center gap-3">
          {filterCount > 0 && (
            <Button variant={active ? 'outline' : 'primary'} onClick={() => use(!active)} aria-pressed={active}>
              {active ? t('Stop using it for listening') : t('Use for listening in the Lab')}
            </Button>
          )}
          {filterCount > 0 && (
            <Button variant="outline" onClick={() => void downloadFromApi(`/v1/room/profiles/${p.id}/equalizer-apo.txt`, 'room-correction.txt').catch((e) => setError(e.message))}>
              <Download size={16} />{t('Equalizer APO settings')}
            </Button>
          )}
          <Button variant="ghost" className="ms-auto" onClick={() => (confirmDelete ? void remove() : setConfirmDelete(true))}>
            <Trash2 size={16} />{confirmDelete ? t('Click again to delete') : t('Delete')}
          </Button>
        </div>
        <p className="mt-3 text-xs text-fg-faint">
          {t('In the Lab, the correction is applied to the players on this computer only, and never to a file. For your DAW and every other app, load the Equalizer APO file (Windows) or enter the same filters in a system-wide EQ.')}
        </p>
      </Card>

      <div className="grid gap-4 lg:grid-cols-2">
        <Card>
          <CardHeader title={t('Resonances and dips below 300 Hz')} />
          {names.map((c) => (
            <div key={c} className="mb-3">
              {names.length > 1 && <div className="label mb-1">{t(CH[c].label)}</div>}
              <ul className="flex flex-col gap-1 text-sm">
                {r.channels[c].resonances.map((x, i) => (
                  <li key={`r${i}`}><span className="font-mono">{fmt(x.freq_hz, 0)} Hz</span> <span className="text-brand">+{fmt(x.level_db, 1)} dB</span> <span className="text-fg-faint">{t('resonance, Q {q}', { q: fmt(x.q, 1) })}</span></li>
                ))}
                {r.channels[c].dips.map((x, i) => (
                  <li key={`d${i}`}><span className="font-mono">{fmt(x.freq_hz, 0)} Hz</span> <span className="text-[#7FB2FF]">{fmt(x.level_db, 1)} dB</span> <span className="text-fg-faint">{t('dip')}</span></li>
                ))}
                {r.channels[c].resonances.length + r.channels[c].dips.length === 0 && <li className="text-fg-muted">{t('Nothing stands out.')}</li>}
              </ul>
            </div>
          ))}
          <p className="text-xs text-fg-faint">
            {t('A dip comes from a reflection cancelling the direct sound. EQ cannot fill it, so the correction leaves it alone: move the speakers or your chair by 20 to 50 cm and measure again.')}
          </p>
        </Card>
        <Card>
          <CardHeader title={t('Decay time (T20)')} hint={t('seconds')} />
          <DecayTable channels={r.channels} />
        </Card>
      </div>
    </div>
  )
}

function ResponseChart({ profile }: { profile: Profile }) {
  const { t } = useI18n()
  const r = profile.response
  const names = Object.keys(r.channels)
  const rows = r.freqs_hz.map((f, i) => {
    const row: Record<string, number> = { f }
    names.forEach((c) => {
      row[c] = r.channels[c].response_db[i]
      row[`${c}c`] = r.channels[c].corrected_db[i]
    })
    return row
  })
  return (
    <div dir="ltr"><ResponsiveContainer width="100%" height={300}>
      <LineChart data={rows} margin={{ top: 8, right: 12, bottom: 0, left: -12 }}>
        <CartesianGrid stroke="#18241F" />
        <ReferenceArea x1={r.band_hz[0]} x2={r.band_hz[1]} fill="#3DDC97" fillOpacity={0.06} />
        <XAxis dataKey="f" type="number" scale="log" domain={[20, 20000]} ticks={FREQ_TICKS} tickFormatter={hz} allowDataOverflow
          stroke="#2E4038" tick={{ fill: '#8E8E96', fontSize: 11 }} />
        <YAxis domain={[-24, 18]} ticks={[-24, -18, -12, -6, 0, 6, 12, 18]} allowDataOverflow stroke="#2E4038" tick={{ fill: '#8E8E96', fontSize: 11 }} />
        <ReferenceLine y={0} stroke="#5A5A62" />
        <Tooltip contentStyle={{ background: '#0E1713', border: '1px solid #2E4038', borderRadius: 8, fontSize: 12 }}
          labelFormatter={(v) => `${fmt(Number(v), 0)} Hz`} formatter={(v: number) => `${fmt(v, 1)} dB`} />
        <Legend wrapperStyle={{ fontSize: 12, color: '#A8A8B0' }} />
        {names.map((c) => (
          <Line key={c} dataKey={c} name={t(CH[c].label)} stroke={CH[c].color} dot={false} strokeWidth={1.5} isAnimationActive={false} />
        ))}
        {names.map((c) => (
          <Line key={`${c}c`} dataKey={`${c}c`} name={t('{channel}, corrected', { channel: t(CH[c].label) })} stroke={CH[c].color} strokeDasharray="4 3" strokeOpacity={0.7}
            dot={false} strokeWidth={1.25} isAnimationActive={false} />
        ))}
      </LineChart>
    </ResponsiveContainer></div>
  )
}

function DecayTable({ channels }: { channels: Record<string, Channel> }) {
  const { t } = useI18n()
  const names = Object.keys(channels)
  const bands = Object.keys(channels[names[0]].decay_s)
  const tone = (v: number | null) => (v === null ? 'text-fg-faint' : v > 0.6 ? 'text-red-300' : v > 0.4 ? 'text-warn' : 'text-fg')
  return (
    <>
      <table className="w-full text-sm">
        <thead><tr className="text-xs text-fg-faint"><th className="py-1 text-start font-normal">{t('Octave')}</th>{names.map((c) => <th key={c} className="text-start font-normal">{t(CH[c].label)}</th>)}</tr></thead>
        <tbody>
          {bands.map((b) => (
            <tr key={b} className="border-t border-ink-700">
              <td className="py-1.5 font-mono">{hz(Number(b))} Hz</td>
              {names.map((c) => {
                const v = channels[c].decay_s[b]
                return <td key={c} className={cn('font-mono', tone(v))}>{v === null ? '—' : fmt(v, 2)}</td>
              })}
            </tr>
          ))}
        </tbody>
      </table>
      <p className="mt-2 text-xs text-fg-faint">
        {t('A small control room sounds even around 0.2 to 0.4 s. Above 0.4 s (yellow) the sound lingers; above 0.6 s (red), add absorption, and bass traps for the low octaves. Values at 63 and 125 Hz scatter more from one measurement to the next. — means the decay could not be read above the noise.')}
      </p>
    </>
  )
}
