'use client'
import { Pause, Play } from 'lucide-react'
import { useEffect, useRef, useState } from 'react'
import WaveSurfer from 'wavesurfer.js'
import { api, ApiError } from '@/lib/api'
import { useT } from '@/lib/i18n/client'
import { fmtDuration } from '@/lib/utils'

type Peaks = { data: number[][]; duration_seconds: number }

/**
 * Streams the original file from storage and draws the waveform from peaks the
 * worker computed, so long files never need to be decoded in the browser.
 */
export function WaveformPlayer({ fileId, onTime }: { fileId: string; onTime?: (t: number) => void }) {
  const t = useT()
  const box = useRef<HTMLDivElement>(null)
  const ws = useRef<WaveSurfer | null>(null)
  const media = useRef<HTMLAudioElement | null>(null)
  const [playing, setPlaying] = useState(false)
  const [time, setTime] = useState(0)
  const [duration, setDuration] = useState(0)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    let cancelled = false
    ;(async () => {
      try {
        const [{ url }, peaks] = await Promise.all([
          api<{ url: string }>(`/v1/audio-files/${fileId}/stream`),
          api<Peaks>(`/v1/audio-files/${fileId}/waveform`),
        ])
        if (cancelled || !box.current) return
        const audio = new Audio()
        media.current = audio
        audio.crossOrigin = 'anonymous'
        audio.preload = 'metadata'
        audio.src = url
        const w = WaveSurfer.create({
          container: box.current,
          media: audio,
          peaks: peaks.data,
          duration: peaks.duration_seconds,
          height: 128,
          waveColor: '#1F6B4C',
          progressColor: '#3DDC97',
          cursorColor: '#EDEDED',
          barWidth: 2,
          barGap: 1,
          barRadius: 2,
          normalize: false,
        })
        setDuration(peaks.duration_seconds)
        w.on('timeupdate', (t) => { setTime(t); onTime?.(t) })
        w.on('play', () => setPlaying(true))
        w.on('pause', () => setPlaying(false))
        w.on('error', () => setError(t('Playback failed for this file.')))
        ws.current = w
      } catch (e) {
        setError(e instanceof ApiError ? e.message : t('Could not load the waveform.'))
      }
    })()
    return () => {
      cancelled = true
      ws.current?.destroy()
      ws.current = null
      // WaveSurfer leaves a media element it was given alone: stop it, or it keeps playing after the page changes
      if (media.current) { media.current.pause(); media.current.removeAttribute('src'); media.current.load() }
      media.current = null
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [fileId, onTime])

  return (
    <div className="flex flex-col gap-3">
      <div className="flex items-center gap-3">
        <button type="button" aria-label={playing ? t('Pause') : t('Play')} onClick={() => ws.current?.playPause()}
          className="flex h-11 w-11 shrink-0 items-center justify-center rounded-full bg-brand text-ink hover:bg-[#6BE8B1]">
          {playing ? <Pause size={18} /> : <Play size={18} className="ml-0.5" />}
        </button>
        <span className="font-mono text-sm">{fmtDuration(time)} / {fmtDuration(duration)}</span>
      </div>
      <div ref={box} dir="ltr" className="w-full" />
      {error && <p role="alert" className="text-sm text-red-300">{error}</p>}
    </div>
  )
}
