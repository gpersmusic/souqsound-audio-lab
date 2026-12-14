// SouqSound Studio, the free DAW: each build of main replaces these files (Studio workflow).
const RELEASE = 'https://github.com/gpersmusic/souqsound-audio-lab/releases/download/studio'

export const STUDIO_DOWNLOAD = {
  windows: `${RELEASE}/SouqSound-Studio-Windows.exe`,
  macos: `${RELEASE}/SouqSound-Studio-macOS.dmg`,
} as const

export type DesktopOS = keyof typeof STUDIO_DOWNLOAD

/** The visitor's desktop system, or null on a phone, Linux or when unsure. */
export function detectDesktopOS(): DesktopOS | null {
  if (typeof navigator === 'undefined') return null
  const ua = navigator.userAgent
  if (/iPhone|iPad|Android/i.test(ua)) return null
  if (/Windows/i.test(ua)) return 'windows'
  if (/Macintosh|Mac OS X/i.test(ua)) return 'macos'
  return null
}
