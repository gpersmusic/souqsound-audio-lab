import type { Config } from 'tailwindcss'

const config: Config = {
  darkMode: ['class'],
  content: ['./src/**/*.{ts,tsx}'],
  theme: {
    extend: {
      colors: {
        ink: { DEFAULT: '#0B0B0C', 900: '#0B0B0C', 800: '#141416', 700: '#1C1C1F', 600: '#26262A', 500: '#3A3A40' },
        amber: { DEFAULT: '#F5A524', soft: '#F3D9A4', deep: '#1A150B' },
        fg: { DEFAULT: '#EDEDED', muted: '#A8A8B0', faint: '#8E8E96' },
      },
      fontFamily: {
        sans: ['var(--font-inter)', 'system-ui', 'sans-serif'],
        display: ['var(--font-grotesk)', 'var(--font-inter)', 'sans-serif'],
        mono: ['var(--font-mono)', 'ui-monospace', 'monospace'],
      },
    },
  },
  plugins: [require('tailwindcss-animate')],
}
export default config
