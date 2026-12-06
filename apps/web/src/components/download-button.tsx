'use client'
import { Download } from 'lucide-react'
import { useState } from 'react'
import { api, ApiError } from '@/lib/api'
import { useT } from '@/lib/i18n/client'
import { cn } from '@/lib/utils'

/** Downloads the stored file as it is (renders are 32-bit float WAV). */
export function DownloadButton({ fileId, label = 'Download WAV', primary = false }: { fileId: string; label?: string; primary?: boolean }) {
  const t = useT()
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  async function go() {
    setBusy(true)
    setError(null)
    try {
      const { url } = await api<{ url: string }>(`/v1/audio-files/${fileId}/download`)
      const a = document.createElement('a')
      a.href = url
      a.rel = 'noopener'
      document.body.appendChild(a)
      a.click()
      a.remove()
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Download failed.'))
    } finally {
      setBusy(false)
    }
  }
  return (
    <span className="inline-flex flex-col">
      <button onClick={() => void go()} disabled={busy}
        className={cn('inline-flex min-h-[40px] items-center gap-2 rounded-lg px-4 text-sm disabled:opacity-50',
          primary ? 'bg-brand font-semibold text-ink hover:bg-[#6BE8B1]' : 'border border-ink-500 hover:bg-ink-700')}>
        <Download size={16} />{busy ? t('Preparing…') : t(label)}
      </button>
      {error && <span className="mt-1 text-xs text-red-300">{error}</span>}
    </span>
  )
}
