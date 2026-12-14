// SouqSound Studio, the DAW (Artist plan and above): each build of main replaces these files (Studio workflow).
const RELEASE = 'https://github.com/gpersmusic/souqsound-audio-lab/releases/download/studio'

export const STUDIO_DOWNLOAD = {
  windows: `${RELEASE}/SouqSound-Studio-Windows.exe`,
  macos: `${RELEASE}/SouqSound-Studio-macOS.dmg`,
} as const

/** Plans that include SouqSound Studio. */
export const STUDIO_PLANS: ReadonlySet<string> = new Set(['artist', 'professional', 'partner', 'owner'])
