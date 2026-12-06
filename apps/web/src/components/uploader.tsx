'use client'
import { useRef, useState } from 'react'
import { Progress } from '@/components/ui/progress'
import { api, ApiError, putWithProgress } from '@/lib/api'
import type { Job } from '@/lib/types'
import { useT } from '@/lib/i18n/client'

const ACCEPT = '.wav,.wave,.aif,.aiff,.flac,.mp3'

type Item = { name: string; phase: 'uploading' | 'validating' | 'queued' | 'error'; progress: number; error?: string }

export function Uploader({ projectId, onUploaded, role = 'original' }: {
  /** Room measurements have no project: they are sent to the Room Calibration endpoint. */
  projectId: string | null
  onUploaded: () => void
  role?: 'original' | 'reference' | 'room_measurement'
}) {
  const t = useT()
  const input = useRef<HTMLInputElement>(null)
  const [items, setItems] = useState<Item[]>([])
  const [drag, setDrag] = useState(false)

  const update = (i: number, patch: Partial<Item>) =>
    setItems((xs) => xs.map((x, j) => (j === i ? { ...x, ...patch } : x)))

  async function send(file: File, i: number) {
    try {
      const created = await api<{ audio_file_id: string; upload: { url: string; headers: Record<string, string> } }>(
        role === 'room_measurement' ? '/v1/room/uploads' : `/v1/projects/${projectId}/uploads`,
        { method: 'POST', body: JSON.stringify(role === 'room_measurement'
          ? { filename: file.name, size_bytes: file.size } : { filename: file.name, size_bytes: file.size, role }) },
      )
      await putWithProgress(created.upload.url, file, created.upload.headers, (p) => update(i, { progress: p }))
      update(i, { phase: 'validating', progress: 1 })
      await api<{ job: Job }>(`/v1/audio-files/${created.audio_file_id}/complete`, { method: 'POST' })
      update(i, { phase: 'queued' })
      onUploaded()
    } catch (e) {
      update(i, { phase: 'error', error: e instanceof ApiError ? e.message : t('Upload failed.') })
      onUploaded()
    }
  }

  function start(files: FileList | null) {
    if (!files?.length) return
    const list = Array.from(files)
    setItems((xs) => {
      const base = xs.length
      list.forEach((f, k) => void send(f, base + k))
      return [...xs, ...list.map((f) => ({ name: f.name, phase: 'uploading' as const, progress: 0 }))]
    })
  }

  return (
    <div
      onDragOver={(e) => { e.preventDefault(); setDrag(true) }}
      onDragLeave={() => setDrag(false)}
      onDrop={(e) => { e.preventDefault(); setDrag(false); start(e.dataTransfer.files) }}
      className={`card flex flex-col gap-3 border-dashed p-6 ${drag ? 'border-brand bg-brand-deep' : 'border-ink-500'}`}
    >
      <div className="label">{role === 'reference' ? t('Upload a reference track') : role === 'room_measurement' ? t('Upload a measurement') : t('Upload a mix')}</div>
      <div className="text-[15px]">{t('Drop a WAV, AIFF, FLAC or MP3 here')}</div>
      <p className="text-sm text-fg-muted">
        {role === 'room_measurement'
          ? t('Your microphone recording of the sweep file (WAV or FLAC, the whole file), or an impulse response exported from REW.')
          : role === 'reference'
          ? t('A finished, commercially released song in the style you are aiming for. Use a WAV or FLAC when you can: MP3 and AAC cut the top octave.')
          : t('Mono or stereo, up to 30 minutes. The format is checked from the file’s content. Your original is stored untouched; every correction will be a new file.')}
      </p>
      <div>
        <button type="button" onClick={() => input.current?.click()}
          className="min-h-[44px] rounded-lg border border-brand px-4 text-sm text-brand hover:bg-brand-deep">
          {t('Choose files')}
        </button>
        <input ref={input} type="file" accept={ACCEPT} multiple className="hidden" onChange={(e) => start(e.target.files)} />
      </div>
      {items.map((it, i) => (
        <div key={i} className="flex flex-col gap-1.5 border-t border-ink-600 pt-3 text-sm">
          <div className="flex justify-between gap-3">
            <span className="truncate">{it.name}</span>
            <span className={it.phase === 'error' ? 'text-red-300' : 'text-fg-muted'}>
              {it.phase === 'uploading' ? `${Math.round(it.progress * 100)}%`
                : it.phase === 'validating' ? t('Checking format…')
                : it.phase === 'queued' ? (role === 'room_measurement' ? t('Uploaded, measuring the room') : t('Uploaded, analysis queued')) : t('Rejected')}
            </span>
          </div>
          {it.phase === 'uploading' && <Progress value={it.progress} label={t('Uploading {name}', { name: it.name })} />}
          {it.error && <p role="alert" className="text-red-300">{it.error}</p>}
        </div>
      ))}
    </div>
  )
}
