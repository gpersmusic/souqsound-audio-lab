'use client'
import { usePathname } from 'next/navigation'
import { useEffect } from 'react'
import { installAudioGuard, stopAllAudio } from '@/lib/audio-guard'

/** Mounted once in the app layout: one track at a time, and silence when the page changes. */
export function AudioGuard() {
  const path = usePathname()
  useEffect(() => { installAudioGuard() }, [])
  useEffect(() => () => stopAllAudio(), [path])
  return null
}
