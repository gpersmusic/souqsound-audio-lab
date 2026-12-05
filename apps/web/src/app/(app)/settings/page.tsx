import { Card, CardHeader } from '@/components/ui/card'
import { createClient } from '@/lib/supabase/server'

export default async function Settings() {
  const supabase = createClient()
  const { data: { user } } = await supabase.auth.getUser()
  const { data: profile } = await supabase.from('users').select('display_name, plan').maybeSingle()
  return (
    <div className="max-w-2xl">
      <div className="label">Settings</div>
      <h1 className="mb-6 mt-1 font-display text-3xl font-semibold">Account</h1>
      <Card>
        <CardHeader title="Profile" />
        <dl className="grid grid-cols-[140px_1fr] gap-y-2 text-sm">
          <dt className="text-fg-muted">Email</dt><dd>{user?.email}</dd>
          <dt className="text-fg-muted">Name</dt><dd>{profile?.display_name ?? '—'}</dd>
          <dt className="text-fg-muted">Plan</dt><dd className="capitalize">{profile?.plan ?? 'free'}</dd>
          <dt className="text-fg-muted">API</dt><dd className="font-mono text-xs">{process.env.NEXT_PUBLIC_API_URL}</dd>
        </dl>
      </Card>
    </div>
  )
}
