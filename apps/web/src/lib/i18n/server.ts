import { cookies, headers } from 'next/headers'
import { LOCALE_COOKIE, pickLocale, type Locale } from './config'
import { makeT } from './translate'

export function getLocale(): Locale {
  return pickLocale(cookies().get(LOCALE_COOKIE)?.value, headers().get('accept-language'))
}

export function getT() {
  return makeT(getLocale())
}
