import { useId } from 'react'
import type { PluginId } from '@/lib/plugins'
import { cn } from '@/lib/utils'

/**
 * Cover art for each plugin, drawn in SVG so it stays sharp at any size and needs no image files.
 * Each plugin has its own colour, all sitting in the Lab's emerald night, with a light film grain.
 */
export const PLUGIN_THEME: Record<PluginId, { from: string; to: string; accent: string; glow: string }> = {
  master: { from: '#04140D', to: '#0F5C3F', accent: '#3DDC97', glow: '#1FBF7E' },
  mix_doctor: { from: '#03141A', to: '#0B5560', accent: '#5FE3D3', glow: '#22B5B0' },
  room: { from: '#050E1C', to: '#163F63', accent: '#7CC8F2', glow: '#2F86C4' },
  vocal_styles: { from: '#1A0805', to: '#8A3414', accent: '#FFB36B', glow: '#F06A2E' },
}

export function PluginArt({ id, className, title }: { id: PluginId; className?: string; title?: string }) {
  const uid = useId().replace(/:/g, '')
  const th = PLUGIN_THEME[id]
  const g = (n: string) => `${n}-${uid}`
  return (
    <svg viewBox="0 0 300 400" preserveAspectRatio="xMidYMid slice" role={title ? 'img' : undefined}
      aria-hidden={title ? undefined : true} aria-label={title} className={cn('block h-full w-full', className)}>
      <defs>
        <linearGradient id={g('bg')} x1="0" y1="0" x2="0.6" y2="1">
          <stop offset="0" stopColor={th.from} />
          <stop offset="1" stopColor={th.to} />
        </linearGradient>
        <radialGradient id={g('glow')} cx="0.5" cy="0.42" r="0.6">
          <stop offset="0" stopColor={th.glow} stopOpacity="0.55" />
          <stop offset="1" stopColor={th.glow} stopOpacity="0" />
        </radialGradient>
        <radialGradient id={g('cone')} cx="0.45" cy="0.4" r="0.6">
          <stop offset="0" stopColor="#2A3B34" />
          <stop offset="0.6" stopColor="#0B1310" />
          <stop offset="1" stopColor="#040806" />
        </radialGradient>
        <linearGradient id={g('shade')} x1="0" y1="0" x2="0" y2="1">
          <stop offset="0.55" stopColor="#000" stopOpacity="0" />
          <stop offset="1" stopColor="#000" stopOpacity="0.75" />
        </linearGradient>
        <filter id={g('grain')} x="0" y="0" width="100%" height="100%">
          <feTurbulence type="fractalNoise" baseFrequency="0.9" numOctaves="2" stitchTiles="stitch" />
          <feColorMatrix values="0 0 0 0 1  0 0 0 0 1  0 0 0 0 1  0 0 0 0.09 0" />
        </filter>
        <filter id={g('soft')}><feGaussianBlur stdDeviation="6" /></filter>
      </defs>

      <rect width="300" height="400" fill={`url(#${g('bg')})`} />
      <rect width="300" height="400" fill={`url(#${g('glow')})`} />
      {id === 'master' && <MasterArt th={th} cone={g('cone')} soft={g('soft')} />}
      {id === 'mix_doctor' && <DoctorArt th={th} soft={g('soft')} />}
      {id === 'room' && <RoomArt th={th} soft={g('soft')} />}
      {id === 'vocal_styles' && <VocalArt th={th} soft={g('soft')} />}
      <rect width="300" height="400" fill={`url(#${g('shade')})`} />
      <rect width="300" height="400" filter={`url(#${g('grain')})`} />
    </svg>
  )
}

type Th = (typeof PLUGIN_THEME)[PluginId]

/** A wall of speaker cones around one glowing loudness dial. */
function MasterArt({ th, cone, soft }: { th: Th; cone: string; soft: string }) {
  const cones: [number, number, number][] = []
  for (let r = 0; r < 5; r++) for (let c = 0; c < 4; c++) cones.push([45 + c * 70, 30 + r * 78, r % 2 ? 26 : 30])
  return (
    <g>
      {cones.map(([x, y, s], i) => (
        <g key={i} opacity={Math.abs(x - 150) < 60 && Math.abs(y - 180) < 90 ? 0.25 : 0.8}>
          <circle cx={x} cy={y} r={s + 6} fill="#06100B" stroke={th.accent} strokeOpacity="0.18" />
          <circle cx={x} cy={y} r={s} fill={`url(#${cone})`} />
          <circle cx={x} cy={y} r={s * 0.55} fill="none" stroke="#fff" strokeOpacity="0.07" />
          <circle cx={x} cy={y} r={s * 0.22} fill="#152019" stroke={th.accent} strokeOpacity="0.35" />
        </g>
      ))}
      <circle cx="150" cy="185" r="78" fill={th.glow} opacity="0.35" filter={`url(#${soft})`} />
      <circle cx="150" cy="185" r="66" fill="#07100C" stroke={th.accent} strokeOpacity="0.5" strokeWidth="1.5" />
      <path d="M 103 232 A 66 66 0 1 1 197 232" fill="none" stroke="#fff" strokeOpacity="0.1" strokeWidth="7" strokeLinecap="round" transform="translate(0 -1)" />
      <path d="M 103 232 A 66 66 0 0 1 182 127" fill="none" stroke={th.accent} strokeWidth="7" strokeLinecap="round" />
      <circle cx="150" cy="185" r="40" fill="#0E1713" stroke="#fff" strokeOpacity="0.08" />
      <line x1="150" y1="185" x2="176" y2="156" stroke={th.accent} strokeWidth="4" strokeLinecap="round" />
      <text x="150" y="214" textAnchor="middle" fontFamily="ui-monospace, monospace" fontSize="11" fill={th.accent} opacity="0.9">−14 LUFS</text>
    </g>
  )
}

/** A spectrum read like a pulse, with the problem zone circled. */
function DoctorArt({ th, soft }: { th: Th; soft: string }) {
  const bars = Array.from({ length: 26 }, (_, i) => {
    const x = 22 + i * 10
    const h = 40 + 90 * Math.exp(-(((i - 7) / 5) ** 2)) + 50 * Math.exp(-(((i - 18) / 3) ** 2)) + 12 * Math.sin(i * 1.7)
    return { x, h }
  })
  return (
    <g>
      {Array.from({ length: 9 }, (_, i) => (
        <line key={i} x1="0" x2="300" y1={60 + i * 32} y2={60 + i * 32} stroke="#fff" strokeOpacity="0.05" />
      ))}
      {bars.map(({ x, h }, i) => (
        <rect key={i} x={x} y={300 - h} width="6" height={h} rx="3" fill={th.accent} opacity={0.25 + 0.5 * (h / 180)} />
      ))}
      <path d="M0 210 L70 210 L88 160 L104 262 L122 120 L140 236 L156 196 L300 196" fill="none" stroke="#fff" strokeOpacity="0.85" strokeWidth="2.5" strokeLinejoin="round" />
      <circle cx="205" cy="190" r="44" fill={th.glow} opacity="0.3" filter={`url(#${soft})`} />
      <circle cx="205" cy="190" r="38" fill="none" stroke={th.accent} strokeWidth="2" strokeDasharray="5 6" />
      <path d="M232 217 L262 247" stroke={th.accent} strokeWidth="6" strokeLinecap="round" />
      <path d="M150 70 h20 M160 60 v20" stroke={th.accent} strokeWidth="5" strokeLinecap="round" />
    </g>
  )
}

/** A room in perspective: two monitors and the sound reaching the listening spot. */
function RoomArt({ th, soft }: { th: Th; soft: string }) {
  return (
    <g>
      {Array.from({ length: 9 }, (_, i) => (
        <line key={`v${i}`} x1={150} y1={150} x2={-90 + i * 60} y2={400} stroke="#fff" strokeOpacity="0.07" />
      ))}
      {Array.from({ length: 6 }, (_, i) => {
        const y = 170 + (i * i) * 9
        return <line key={`h${i}`} x1="0" x2="300" y1={y} y2={y} stroke="#fff" strokeOpacity="0.06" />
      })}
      {[0, 1, 2, 3, 4].map((i) => (
        <ellipse key={i} cx="150" cy="300" rx={30 + i * 32} ry={10 + i * 11} fill="none" stroke={th.accent} strokeOpacity={0.55 - i * 0.1} strokeWidth="1.5" />
      ))}
      <circle cx="150" cy="300" r="22" fill={th.glow} opacity="0.5" filter={`url(#${soft})`} />
      <circle cx="150" cy="300" r="6" fill={th.accent} />
      {[62, 238].map((x) => (
        <g key={x}>
          <rect x={x - 30} y="88" width="60" height="96" rx="8" fill="#08111D" stroke={th.accent} strokeOpacity="0.4" />
          <circle cx={x} cy="114" r="11" fill="#030810" stroke="#fff" strokeOpacity="0.15" />
          <circle cx={x} cy="152" r="21" fill="#030810" stroke="#fff" strokeOpacity="0.15" />
          <circle cx={x} cy="152" r="7" fill="#132538" />
          <path d={`M${x} 184 L150 300`} stroke={th.accent} strokeOpacity="0.35" strokeDasharray="3 5" />
        </g>
      ))}
    </g>
  )
}

/** A microphone in rising smoke. */
function VocalArt({ th, soft }: { th: Th; soft: string }) {
  const ribbons = [
    'M-20 330 C 60 260, 40 180, 120 150 S 240 60, 330 40',
    'M-20 360 C 80 300, 90 220, 160 190 S 260 120, 330 110',
    'M-20 290 C 30 230, 70 140, 140 110 S 220 20, 300 -10',
    'M-10 390 C 110 340, 150 260, 210 240 S 290 200, 330 190',
  ]
  return (
    <g>
      {ribbons.map((d, i) => (
        <path key={i} d={d} fill="none" stroke={i % 2 ? '#FF7A59' : th.accent} strokeOpacity={0.5 - i * 0.08} strokeWidth={18 - i * 3} strokeLinecap="round" filter={`url(#${soft})`} />
      ))}
      {ribbons.map((d, i) => (
        <path key={`t${i}`} d={d} fill="none" stroke="#FFE2C4" strokeOpacity="0.35" strokeWidth="1.2" />
      ))}
      <g transform="translate(150 175)">
        <ellipse cx="0" cy="-34" rx="44" ry="58" fill={th.glow} opacity="0.35" filter={`url(#${soft})`} />
        <rect x="-30" y="-92" width="60" height="100" rx="30" fill="#1C0B06" stroke={th.accent} strokeWidth="2" />
        {Array.from({ length: 6 }, (_, i) => (
          <line key={i} x1="-22" x2="22" y1={-72 + i * 12} y2={-72 + i * 12} stroke={th.accent} strokeOpacity="0.35" />
        ))}
        <path d="M-44 -20 C -44 40, 44 40, 44 -20" fill="none" stroke={th.accent} strokeOpacity="0.8" strokeWidth="3" />
        <line x1="0" y1="24" x2="0" y2="74" stroke={th.accent} strokeOpacity="0.8" strokeWidth="3" />
        <rect x="-26" y="74" width="52" height="7" rx="3.5" fill={th.accent} opacity="0.8" />
      </g>
    </g>
  )
}
