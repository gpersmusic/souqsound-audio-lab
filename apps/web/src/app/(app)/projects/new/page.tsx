'use client'
import { useRouter } from 'next/navigation'
import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { api, ApiError } from '@/lib/api'

export default function NewProject() {
  const router = useRouter()
  const [name, setName] = useState('')
  const [genre, setGenre] = useState('')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)

  async function submit(e: React.FormEvent) {
    e.preventDefault()
    setBusy(true)
    setError(null)
    try {
      const p = await api<{ id: string }>('/v1/projects', { method: 'POST', body: JSON.stringify({ name, genre: genre || null }) })
      router.push(`/projects/${p.id}`)
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Could not create the project.')
      setBusy(false)
    }
  }

  return (
    <div className="max-w-xl">
      <div className="label">New Project</div>
      <h1 className="mb-6 mt-1 font-display text-3xl font-semibold">Start a project</h1>
      <Card>
        <form onSubmit={submit} className="flex flex-col gap-4">
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">Project name
            <Input required maxLength={200} value={name} onChange={(e) => setName(e.target.value)} placeholder="Song title" />
          </label>
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">Genre (optional)
            <Input maxLength={80} value={genre} onChange={(e) => setGenre(e.target.value)} placeholder="Trap, Boom Bap, R&B…" />
          </label>
          {error && <p role="alert" className="text-sm text-red-300">{error}</p>}
          <Button type="submit" disabled={busy}>{busy ? 'Creating…' : 'Create project'}</Button>
        </form>
      </Card>
    </div>
  )
}
