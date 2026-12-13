import { createServerClient, type CookieOptions } from '@supabase/ssr'
import { cookies } from 'next/headers'
import { AUTH_COOKIE, serverSupabaseUrl } from './config'

export async function createClient() {
  const cookieStore = await cookies()
  return createServerClient(
    serverSupabaseUrl(),
    process.env.NEXT_PUBLIC_SUPABASE_ANON_KEY!,
    {
      db: { schema: 'audiolab' },
      cookieOptions: { name: AUTH_COOKIE },
      cookies: {
        getAll: () => cookieStore.getAll(),
        setAll: (list: { name: string; value: string; options?: CookieOptions }[]) => {
          try {
            list.forEach(({ name, value, options }) => cookieStore.set(name, value, options))
          } catch {
            // called from a Server Component: middleware refreshes the session instead
          }
        },
      },
    },
  )
}
