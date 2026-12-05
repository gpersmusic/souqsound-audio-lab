# Starts Souqsound Audio Lab on this Windows PC: local Supabase + Docker stack.
# Requirements: Docker Desktop (running) and Node.js 20 or newer.
$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..")

Write-Host "1/3 Starting local Supabase (first run downloads images, several minutes)..."
npx --yes supabase@latest start -x studio,imgproxy,edge-runtime,logflare,vector,supavisor,storage-api,mailpit,realtime,postgres-meta
if ($LASTEXITCODE -ne 0) { throw "Supabase did not start. Is Docker Desktop running?" }

if (-not (Test-Path ".env")) {
  Copy-Item ".env.local-supabase" ".env"
  Write-Host "Created .env from .env.local-supabase"
}

Write-Host "2/3 Building and starting web app, API, worker and Redis..."
docker compose up --build -d
if ($LASTEXITCODE -ne 0) { throw "docker compose failed" }

Write-Host "3/3 Waiting for the API..."
for ($i = 0; $i -lt 60; $i++) {
  try { Invoke-RestMethod http://localhost:8000/v1/health | Out-Null; break } catch { Start-Sleep 2 }
}
Write-Host ""
Write-Host "Audio Lab is running: http://localhost:3000"
Write-Host "Create an account on the sign-in page (local only, no email needed)."
Write-Host "Stop everything with: docker compose down; npx supabase stop"
Start-Process "http://localhost:3000"
