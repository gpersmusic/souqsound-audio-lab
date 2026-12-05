/** One cookie name for browser and server, even when they reach Supabase by
 * different hostnames (for example localhost in the browser and
 * host.docker.internal inside a container). */
export const AUTH_COOKIE = 'sb-audiolab-auth-token'

/** Server-side code may need a different URL than the browser (SUPABASE_URL). */
export function serverSupabaseUrl(): string {
  return process.env.SUPABASE_URL || process.env.NEXT_PUBLIC_SUPABASE_URL!
}
