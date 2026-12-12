'use client'
import { PluginArt, PLUGIN_THEME } from '@/components/plugins/plugin-art'
import { PLUGIN_IDS, type PluginId } from '@/lib/plugins'
import { cn } from '@/lib/utils'

/**
 * The top of each studio page, in the look of the plugin cards: the tool's colour and
 * cover art, its tag in small capitals and the page title. `art="all"` fans the four
 * covers out (dashboard, downloads).
 */
export function ToolHero({ art, tag, title, children, action }: {
  art: PluginId | 'all'; tag: string; title: string; children?: React.ReactNode; action?: React.ReactNode
}) {
  const th = PLUGIN_THEME[art === 'all' ? 'master' : art]
  return (
    <header className="relative isolate overflow-hidden rounded-[28px] border border-white/10 shadow-2xl shadow-black/40"
      style={{ background: `linear-gradient(115deg, ${th.from} 0%, ${th.from} 35%, ${th.to} 100%)` }}>
      <div aria-hidden="true" className="pointer-events-none absolute inset-0 -z-10"
        style={{ background: `radial-gradient(ellipse 55% 90% at 78% 50%, ${th.glow}55, transparent 70%)` }} />
      {art === 'all' ? (
        <div aria-hidden="true" className="pointer-events-none absolute inset-y-0 end-0 -z-10 hidden w-[46%] sm:block">
          {PLUGIN_IDS.map((id, i) => (
            <div key={id} className="absolute top-1/2 h-[150px] w-[112px] overflow-hidden rounded-2xl border border-white/15 shadow-xl shadow-black/50"
              style={{ insetInlineEnd: `${8 + i * 17}%`, transform: `translateY(-50%) rotate(${(i - 1.5) * 6}deg)`, zIndex: 4 - i }}>
              <PluginArt id={id} />
            </div>
          ))}
        </div>
      ) : (
        <div aria-hidden="true" className="pointer-events-none absolute inset-y-0 end-0 -z-10 w-[44%] opacity-80
          [mask-image:linear-gradient(to_left,#000_35%,transparent)] rtl:[mask-image:linear-gradient(to_right,#000_35%,transparent)]">
          <PluginArt id={art} />
        </div>
      )}
      <div className="relative px-6 py-8 md:px-9 md:py-10">
        <div className={cn('max-w-2xl', art === 'all' ? 'sm:max-w-[52%]' : 'sm:max-w-[56%]')}>
          <div className="text-xs font-semibold uppercase tracking-[0.18em]" style={{ color: th.accent }}>{tag}</div>
          <h1 className="mt-2 font-display text-3xl font-semibold text-white md:text-4xl">{title}</h1>
          {children && <p className="mt-2 text-sm leading-relaxed text-white/70">{children}</p>}
          {action && <div className="mt-5">{action}</div>}
        </div>
      </div>
    </header>
  )
}
