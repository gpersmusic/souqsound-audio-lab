import { redirect } from 'next/navigation'
import { AudioGuard } from '@/components/audio-guard'
import { Sidebar } from '@/components/sidebar'
import { createClient } from '@/lib/supabase/server'

export default async function AppLayout({ children }: { children: React.ReactNode }) {
  const supabase = await createClient()
  const { data: { user } } = await supabase.auth.getUser()
  if (!user) redirect('/login')
  return (
    <div className="relative flex min-h-screen flex-col md:flex-row">
      <div aria-hidden className="pointer-events-none fixed inset-0 -z-10 bg-[radial-gradient(60%_45%_at_85%_0%,rgba(31,191,126,0.10),transparent_70%),radial-gradient(40%_35%_at_10%_100%,rgba(34,181,176,0.06),transparent_70%)]" />
      <AudioGuard />
      <Sidebar email={user.email ?? null} />
      <main className="mx-auto w-full min-w-0 max-w-[1240px] flex-1 px-5 py-7 md:px-8">{children}</main>
    </div>
  )
}
