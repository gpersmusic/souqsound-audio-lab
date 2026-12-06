'use client'
import { Pause, Play } from 'lucide-react'
import { useEffect, useRef, useState, useId } from 'react'
import type { PreviewResult } from '@/lib/types'
import { useT } from '@/lib/i18n/client'
import { cn, fmt } from '@/lib/utils'

/** Plays the original and processed preview in sync; switching is instant. With
 * loudness matching on, the louder one is turned down by the measured
 * difference so the comparison is about tone, not level. */
export function ABPlayer({ preview }: { preview: PreviewResult }) {
  const t_ = useT()
  const a = useRef<HTMLAudioElement>(null)
  const groupId = useId()
  const b = useRef<HTMLAudioElement>(null)
  const [side, setSide] = useState<'A' | 'B'>('B')
  const [playing, setPlaying] = useState(false)
  const [matched, setMatched] = useState(true)
  const [t, setT] = useState(0)
  const diff = preview.loudness_match_db // original minus processed, in LU

  useEffect(() => {
    const va = a.current, vb = b.current
    if (!va || !vb) return
    let ga = 1, gb = 1
    if (matched && diff !== null) {
      if (diff > 0) ga = 10 ** (-diff / 20)
      else gb = 10 ** (diff / 20)
    }
    va.volume = side === 'A' ? ga : 0
    vb.volume = side === 'B' ? gb : 0
  }, [side, matched, diff])

  useEffect(() => { setPlaying(false); setT(0) }, [preview])

  function toggle() {
    const va = a.current, vb = b.current
    if (!va || !vb) return
    if (playing) { va.pause(); vb.pause(); setPlaying(false); return }
    vb.currentTime = va.currentTime
    void Promise.all([va.play(), vb.play()]).then(() => setPlaying(true))
  }

  return (
    <div className="flex flex-col gap-3">
      <audio ref={a} data-audio-group={groupId} src={preview.original_url} preload="auto" crossOrigin="anonymous"
        onTimeUpdate={(e) => {
          const ct = e.currentTarget.currentTime
          setT(ct)
          if (b.current && Math.abs(b.current.currentTime - ct) > 0.05) b.current.currentTime = ct
        }}
        onEnded={() => setPlaying(false)} />
      <audio ref={b} data-audio-group={groupId} src={preview.processed_url} preload="auto" crossOrigin="anonymous" />
      <div className="flex flex-wrap items-center gap-3">
        <button onClick={toggle} aria-label={playing ? t_('Pause') : t_('Play')}
          className="flex h-11 w-11 shrink-0 items-center justify-center rounded-full bg-brand text-ink">{playing ? <Pause size={18} /> : <Play size={18} />}</button>
        <div className="inline-flex overflow-hidden rounded-lg border border-ink-500" role="group" aria-label={t_('Choose what you hear')}>
          {(['A', 'B'] as const).map((s) => (
            <button key={s} onClick={() => setSide(s)} aria-pressed={side === s}
              className={cn('min-h-[40px] px-4 text-sm', side === s ? 'bg-brand font-semibold text-ink' : 'hover:bg-ink-700')}>
              {s === 'A' ? `A · ${t_('Original')}` : `B · ${t_('Processed')}`}
            </button>
          ))}
        </div>
        <label className="flex items-center gap-2 text-sm text-fg-muted">
          <input type="checkbox" className="accent-brand" checked={matched} onChange={(e) => setMatched(e.target.checked)} disabled={diff === null} />
          {t_('Loudness-matched')} {diff !== null && <span className="font-mono text-xs">({fmt(Math.abs(diff), 2)} LU)</span>}
        </label>
        <span className="ms-auto font-mono text-xs text-fg-faint">{fmt(preview.start_seconds + t, 1)} s</span>
      </div>
      <div dir="ltr" className="h-1 w-full overflow-hidden rounded bg-ink-600">
        <div className="h-full bg-brand" style={{ width: `${(t / preview.duration_seconds) * 100}%` }} />
      </div>
      <dl className="grid grid-cols-[minmax(0,1fr)_auto_auto] gap-x-6 gap-y-1 text-sm">
        <dt className="text-fg-faint">{t_('This section')}</dt><dd className="label text-end">A</dd><dd className="label text-end">B</dd>
        <dt className="text-fg-muted">{t_('Integrated loudness')}</dt>
        <dd className="text-right font-mono">{fmt(preview.original.integrated_lufs)} LUFS</dd>
        <dd className="text-right font-mono">{fmt(preview.processed.integrated_lufs)} LUFS</dd>
        <dt className="text-fg-muted">{t_('True peak')}</dt>
        <dd className="text-right font-mono">{fmt(preview.original.true_peak_dbtp, 2)} dBTP</dd>
        <dd className={cn('text-right font-mono', (preview.processed.true_peak_dbtp ?? -99) > 0 && 'text-warn')}>{fmt(preview.processed.true_peak_dbtp, 2)} dBTP</dd>
      </dl>
    </div>
  )
}
