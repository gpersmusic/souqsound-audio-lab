'use client'
import { Pause, Play } from 'lucide-react'
import { useEffect, useRef, useState, useId } from 'react'
import { api, ApiError } from '@/lib/api'
import { useT } from '@/lib/i18n/client'
import { cn, fmt, fmtDuration } from '@/lib/utils'

/**
 * Whole-track before/after. Both files play in sync; Bypass switches to the
 * original instantly at the same position. With loudness matching on, the
 * louder version is turned down by the measured integrated-loudness difference
 * so you compare tone and dynamics, not level.
 */
export function CompareView({ originalId, processedId, originalLufs, processedLufs, labels = ['original', 'corrected'] }: {
  originalId: string
  processedId: string
  originalLufs: number | null
  processedLufs: number | null
  /** names shown for [originalId, processedId] */
  labels?: [string, string]
}) {
  const t_ = useT()
  const a = useRef<HTMLAudioElement>(null)
  const groupId = useId()
  const b = useRef<HTMLAudioElement>(null)
  const [urls, setUrls] = useState<[string, string] | null>(null)
  const [bypass, setBypass] = useState(false)
  const [matched, setMatched] = useState(true)
  const [playing, setPlaying] = useState(false)
  const [t, setT] = useState(0)
  const [dur, setDur] = useState(0)
  const [error, setError] = useState<string | null>(null)
  const diff = originalLufs !== null && processedLufs !== null ? originalLufs - processedLufs : null

  useEffect(() => {
    let off = false
    ;(async () => {
      try {
        const [x, y] = await Promise.all([
          api<{ url: string }>(`/v1/audio-files/${originalId}/stream`),
          api<{ url: string }>(`/v1/audio-files/${processedId}/stream`),
        ])
        if (!off) setUrls([x.url, y.url])
      } catch (e) {
        if (!off) setError(e instanceof ApiError ? e.message : t_('Could not load the audio.'))
      }
    })()
    return () => { off = true }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [originalId, processedId])

  useEffect(() => {
    const va = a.current, vb = b.current
    if (!va || !vb) return
    let ga = 1, gb = 1
    if (matched && diff !== null) {
      if (diff > 0) ga = 10 ** (-diff / 20)
      else gb = 10 ** (diff / 20)
    }
    // muted does the switching (it also works where volume is read-only, as on iOS)
    va.muted = !bypass
    vb.muted = bypass
    va.volume = ga
    vb.volume = gb
  }, [bypass, matched, diff, urls])

  function toggle() {
    const va = a.current, vb = b.current
    if (!va || !vb) return
    if (playing) { va.pause(); vb.pause(); setPlaying(false); return }
    va.currentTime = vb.currentTime
    void Promise.all([va.play(), vb.play()]).then(() => setPlaying(true)).catch(() => setError(t_('Playback was blocked by the browser.')))
  }

  function seek(frac: number) {
    const va = a.current, vb = b.current
    if (!va || !vb || !dur) return
    va.currentTime = vb.currentTime = frac * dur
    setT(frac * dur)
  }

  if (error) return <p className="text-sm text-red-300">{error}</p>
  if (!urls) return <p className="text-sm text-fg-muted">{t_('Loading audio…')}</p>
  return (
    <div className="flex flex-col gap-3">
      <audio ref={a} data-audio-group={groupId} src={urls[0]} preload="auto" crossOrigin="anonymous" />
      <audio ref={b} data-audio-group={groupId} src={urls[1]} preload="auto" crossOrigin="anonymous"
        onLoadedMetadata={(e) => setDur(e.currentTarget.duration)}
        onTimeUpdate={(e) => {
          const ct = e.currentTarget.currentTime
          setT(ct)
          if (a.current && Math.abs(a.current.currentTime - ct) > 0.04) a.current.currentTime = ct
        }}
        onEnded={() => setPlaying(false)} />
      <div className="flex flex-wrap items-center gap-3">
        <button onClick={toggle} aria-label={playing ? t_('Pause') : t_('Play')}
          className="flex h-11 w-11 shrink-0 items-center justify-center rounded-full bg-brand text-ink">{playing ? <Pause size={18} /> : <Play size={18} />}</button>
        <button onClick={() => setBypass((v) => !v)} aria-pressed={bypass}
          className={cn('min-h-[40px] rounded-lg border px-4 text-sm font-semibold',
            bypass ? 'border-brand bg-brand/15 text-brand' : 'border-ink-500 hover:bg-ink-700')}>
          Bypass {bypass ? `ON · ${t_(labels[0])}` : `OFF · ${t_(labels[1])}`}
        </button>
        <label className="flex items-center gap-2 text-sm text-fg-muted">
          <input type="checkbox" className="accent-brand" checked={matched} disabled={diff === null}
            onChange={(e) => setMatched(e.target.checked)} />
          {t_('Loudness-matched')} {diff !== null && <span className="font-mono text-xs">({fmt(Math.abs(diff), 2)} LU)</span>}
        </label>
        <span className="ms-auto font-mono text-xs text-fg-faint">{fmtDuration(t)} / {fmtDuration(dur)}</span>
      </div>
      <div role="slider" tabIndex={0} aria-label={t_('Position')} aria-valuemin={0} aria-valuemax={Math.round(dur)} aria-valuenow={Math.round(t)}
        dir="ltr" className="h-3 w-full cursor-pointer overflow-hidden rounded bg-ink-600"
        onClick={(e) => { const r = e.currentTarget.getBoundingClientRect(); seek((e.clientX - r.left) / r.width) }}
        onKeyDown={(e) => {
          if (e.key === 'ArrowRight') seek(Math.min(1, (t + 5) / (dur || 1)))
          if (e.key === 'ArrowLeft') seek(Math.max(0, (t - 5) / (dur || 1)))
          if (e.key === ' ') { e.preventDefault(); toggle() }
        }}>
        <div className={cn('h-full', bypass ? 'bg-fg-muted' : 'bg-brand')} style={{ width: `${dur ? (t / dur) * 100 : 0}%` }} />
      </div>
      <p className="text-xs text-fg-faint">
        {t_('{a} {la} LUFS · {b} {lb} LUFS (whole track, measured).', {
          a: t_(labels[0][0].toUpperCase() + labels[0].slice(1)), la: fmt(originalLufs), b: t_(labels[1]), lb: fmt(processedLufs) })}
      </p>
    </div>
  )
}
