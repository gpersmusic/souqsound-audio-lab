import { createServerClient, type CookieOptions } from '@supabase/ssr'
import { NextResponse, type NextRequest } from 'next/server'
import { AUTH_COOKIE, serverSupabaseUrl } from '@/lib/supabase/config'

const PUBLIC_PATHS = ['/login', '/plugins']

export async function middleware(request: NextRequest) {
  let response = NextResponse.next({ request })
  const supabase = createServerClient(
    serverSupabaseUrl(),
    process.env.NEXT_PUBLIC_SUPABASE_ANON_KEY!,
    {
      cookieOptions: { name: AUTH_COOKIE },
      cookies: {
        getAll: () => request.cookies.getAll(),
        setAll: (list: { name: string; value: string; options?: CookieOptions }[]) => {
          list.forEach(({ name, value }) => request.cookies.set(name, value))
          response = NextResponse.next({ request })
          list.forEach(({ name, value, options }) => response.cookies.set(name, value, options))
        },
      },
    },
  )
  const {
    data: { user },
  } = await supabase.auth.getUser()
  const path = request.nextUrl.pathname
  const isPublic = path === '/' || PUBLIC_PATHS.some((p) => path === p || path.startsWith(`${p}/`))
  if (!user && !isPublic) {
    const url = request.nextUrl.clone()
    url.pathname = '/login'
    // come back here after signing in (e.g. the plugin activation page and its code)
    url.search = path === '/activate' ? `?next=${encodeURIComponent(path + request.nextUrl.search)}` : ''
    return NextResponse.redirect(url)
  }
  if (user && path === '/login') {
    const url = request.nextUrl.clone()
    const next = request.nextUrl.searchParams.get('next') ?? ''
    url.pathname = next.startsWith('/activate') ? '/activate' : '/dashboard'
    url.search = next.startsWith('/activate') ? next.slice('/activate'.length) : ''
    return NextResponse.redirect(url)
  }
  return response
}

export const config = {
  matcher: ['/((?!_next/static|_next/image|favicon.ico).*)'],
}
