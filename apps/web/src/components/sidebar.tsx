'use client'
import Link from 'next/link'
import { usePathname, useRouter } from 'next/navigation'
import { LanguageSwitcher } from '@/components/language-switcher'
import { Logo } from '@/components/logo'
import { useT } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { MonitoringToggle } from '@/components/room/monitoring-toggle'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

export const NAV = [
  { href: '/dashboard', label: tk('Dashboard') },
  { href: '/projects/new', label: tk('New Project') },
  { href: '/mix-doctor', label: tk('Mix Doctor') },
  { href: '/ai-correction', label: tk('AI Correction') },
  { href: '/mastering', label: tk('Mastering Studio') },
  { href: '/reference', label: tk('Reference Studio') },
  { href: '/room', label: tk('Room Calibration') },
  { href: '/export', label: tk('Export Center') },
  { href: '/downloads', label: tk('Downloads') },
  { href: '/settings', label: tk('Settings') },
]

export function Sidebar({ email }: { email: string | null }) {
  const path = usePathname()
  const router = useRouter()
  const t = useT()
  return (
    <nav aria-label={t('Main')} className="flex w-full flex-col gap-1 border-b border-ink-700 p-4 md:min-h-screen md:w-60 md:border-b-0 md:border-e">
      <div className="px-3 pb-6 pt-1">
        <div className="flex items-center justify-between gap-2">
          <Logo className="text-lg" size={26} />
          <LanguageSwitcher />
        </div>
        <div className="mt-1 text-xs text-fg-faint">{t('Your Studio. Your Sound. Your Master.')}</div>
      </div>
      <div className="flex flex-wrap gap-1 md:flex-col">
        {NAV.map((n) => {
          const active = path === n.href || (n.href !== '/dashboard' && path.startsWith(n.href))
          return (
            <Link key={n.href} href={n.href}
              className={cn('flex items-center gap-2.5 rounded-lg px-3 py-2.5 text-sm',
                active ? 'bg-brand-deep text-brand' : 'text-fg-muted hover:bg-ink-700 hover:text-fg')}>
              <span className={cn('h-1.5 w-1.5 rounded-full', active ? 'bg-brand' : 'bg-ink-500')} />
              {t(n.label)}
            </Link>
          )
        })}
      </div>
      <MonitoringToggle className="mt-4 md:mx-1" />
      <div className="mt-auto hidden px-3 pt-6 text-xs text-fg-faint md:block">
        <div className="truncate">{email}</div>
        <button className="mt-2 text-fg-muted hover:text-brand"
          onClick={async () => { await createClient().auth.signOut(); router.push('/login'); router.refresh() }}>
          {t('Sign out')}
        </button>
      </div>
    </nav>
  )
}
