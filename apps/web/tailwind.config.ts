import type { Config } from 'tailwindcss'

const config: Config = {
  darkMode: ['class'],
  content: ['./src/**/*.{ts,tsx}'],
  theme: {
    extend: {
      colors: {
        // deep emerald night: surfaces carry a trace of green so the brand glow sits in them naturally
        ink: { DEFAULT: '#07100C', 900: '#07100C', 800: '#0E1713', 700: '#14201B', 600: '#1D2B25', 500: '#2E4038' },
        brand: { DEFAULT: '#3DDC97', soft: '#BDF2D8', deep: '#0C2A1F', glow: '#0F7A52' },
        warn: { DEFAULT: '#F2B84B' },
        fg: { DEFAULT: '#ECF2EE', muted: '#A3B3AA', faint: '#84958C' },
      },
      fontFamily: {
        sans: ['var(--font-inter)', 'var(--font-arabic)', 'system-ui', 'sans-serif'],
        display: ['var(--font-grotesk)', 'var(--font-inter)', 'var(--font-arabic)', 'sans-serif'],
        serif: ['var(--font-serif)', 'var(--font-arabic)', 'Georgia', 'serif'],
        mono: ['var(--font-mono)', 'ui-monospace', 'monospace'],
      },
    },
  },
  plugins: [require('tailwindcss-animate')],
}
export default config
