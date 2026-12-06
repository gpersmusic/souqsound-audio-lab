// Checks that every text passed to t(), t_(), tr() or tk() in src/ has a French and an Arabic
// translation, and that each translation keeps the same {placeholders}.
// Usage: node scripts/i18n-check.mjs [--missing]   (--missing prints the untranslated keys as JSON)
import { readdirSync, readFileSync, statSync } from 'node:fs'
import { join } from 'node:path'

const SRC = new URL('../src/', import.meta.url).pathname
const files = []
const walk = (d) => readdirSync(d).forEach((f) => {
  const p = join(d, f)
  if (statSync(p).isDirectory()) walk(p)
  else if (/\.tsx?$/.test(f) && !p.includes('/lib/i18n/fr.ts') && !p.includes('/lib/i18n/ar.ts')) files.push(p)
})
walk(SRC)

const CALL = /\b(?:t|t_|tr|tk)\(\s*(['"])((?:\\.|(?!\1)[^\\])*)\1/g
// t(n === 1 ? 'one {n} thing' : '{n} things', ...)
const TERNARY = /\b(?:t|t_|tr)\([^()'"]*\?\s*'([^']*)'\s*:\s*'([^']*)'/g
const unescape = (s) => s.replace(/\\(.)/g, '$1')
const keys = new Map()
for (const f of files) {
  const src = readFileSync(f, 'utf8')
  for (const m of src.matchAll(CALL)) {
    const k = unescape(m[2])
    if (k && !keys.has(k)) keys.set(k, f.replace(SRC, ''))
  }
  for (const m of src.matchAll(TERNARY)) for (const k of [m[1], m[2]]) if (k && !keys.has(k)) keys.set(k, f.replace(SRC, ''))
}

function loadDict(name) {
  const src = readFileSync(join(SRC, 'lib/i18n', `${name}.ts`), 'utf8')
  const body = src.slice(src.indexOf('{', src.indexOf('= {')))
  // the dictionaries are plain object literals of string pairs
  return Function(`return (${body.replace(/;\s*$/, '')})`)()
}

const holes = (s) => new Set([...s.matchAll(/\{(\w+)\}/g)].map((m) => m[1]))
let bad = 0
const missing = {}
for (const lang of ['fr', 'ar']) {
  const d = loadDict(lang)
  for (const [k, where] of keys) {
    if (!(k in d)) { (missing[lang] ??= []).push(k); bad++; continue }
    // a translation may leave a placeholder out (Arabic singulars say "one file", not "1 file"), never add one
    const kh = holes(k)
    if ([...holes(d[k])].some((h) => !kh.has(h))) { console.error(`${lang}: unknown placeholder in "${d[k]}"`); bad++ }
  }
  for (const k of Object.keys(d)) if (!keys.has(k)) console.warn(`${lang}: unused key "${k}"`)
}
if (process.argv.includes('--missing')) console.log(JSON.stringify(missing, null, 1))
else for (const [lang, ks] of Object.entries(missing)) ks.forEach((k) => console.error(`${lang}: missing "${k}" (${keys.get(k)})`))
console.log(`${keys.size} keys, ${bad} problems`)
process.exit(bad ? 1 : 0)
