import { SubscriptionCard } from '@/components/billing/subscription-card'
import { Card, CardHeader } from '@/components/ui/card'
import { getT } from '@/lib/i18n/server'
import { createClient } from '@/lib/supabase/server'

export default async function Settings() {
  const t = getT()
  const supabase = createClient()
  const { data: { user } } = await supabase.auth.getUser()
  const { data: profile } = await supabase.from('users').select('display_name').maybeSingle()
  return (
    <div className="flex max-w-2xl flex-col gap-5">
      <div className="label">{t('Settings')}</div>
      <h1 className="mt-1 font-display text-3xl font-semibold">{t('Account')}</h1>
      <Card>
        <CardHeader title={t('Profile')} />
        <dl className="grid grid-cols-[140px_1fr] gap-y-2 text-sm">
          <dt className="text-fg-muted">{t('Email')}</dt><dd>{user?.email}</dd>
          <dt className="text-fg-muted">{t('Name')}</dt><dd>{profile?.display_name ?? '—'}</dd>
          <dt className="text-fg-muted">API</dt><dd dir="ltr" className="font-mono text-xs">{process.env.NEXT_PUBLIC_API_URL}</dd>
        </dl>
      </Card>
      <SubscriptionCard />
    </div>
  )
}
