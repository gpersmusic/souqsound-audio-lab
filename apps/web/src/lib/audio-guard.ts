/**
 * One thing plays at a time across the app.
 *
 * Every media element that starts playing is remembered. When one starts, the
 * others are paused, except those in the same group (data-audio-group), such
 * as the two synced tracks of an A/B player. On page changes everything stops.
 * Players created with `new Audio()` are not in the page, so a DOM query would
 * miss them: the guard hooks HTMLMediaElement.play to see all of them.
 */
import { resumeMonitoring, routeThroughMonitoring } from './monitoring'

const playing = new Set<HTMLMediaElement>()
let installed = false

const group = (el: HTMLMediaElement) => el.dataset.audioGroup ?? null

export function installAudioGuard() {
  if (installed || typeof window === 'undefined') return
  installed = true
  const play = HTMLMediaElement.prototype.play
  HTMLMediaElement.prototype.play = function (this: HTMLMediaElement) {
    const g = group(this)
    for (const other of Array.from(playing)) {
      if (other !== this && (g === null || group(other) !== g)) other.pause()
    }
    playing.add(this)
    // the room correction (if chosen on this computer) is applied to everything the Lab plays
    try { routeThroughMonitoring(this); resumeMonitoring() } catch { /* never block playback */ }
    return play.call(this)
  }
  // drop elements that stopped, so the set does not keep them alive
  document.addEventListener('pause', (e) => playing.delete(e.target as HTMLMediaElement), true)
  document.addEventListener('ended', (e) => playing.delete(e.target as HTMLMediaElement), true)
}

export function stopAllAudio() {
  for (const el of Array.from(playing)) el.pause()
  playing.clear()
  document.querySelectorAll('audio, video').forEach((el) => (el as HTMLMediaElement).pause())
}
