/** @type {import('next').NextConfig} */
const nextConfig = {
  output: 'standalone',
  reactStrictMode: true,
  // do not announce the framework in every response
  poweredByHeader: false,
  // the site does not use the image optimizer; keep it off (it has had serious flaws)
  images: { unoptimized: true },
}
export default nextConfig
