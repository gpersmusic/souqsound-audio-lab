#!/usr/bin/env bash
# Starts Souqsound Audio Lab locally (macOS/Linux): local Supabase + Docker stack.
set -euo pipefail
cd "$(dirname "$0")/.."
echo "1/3 Starting local Supabase (first run downloads images, several minutes)..."
npx --yes supabase@latest start -x studio,imgproxy,edge-runtime,logflare,vector,supavisor,storage-api,mailpit,realtime,postgres-meta
[ -f .env ] || { cp .env.local-supabase .env; echo "Created .env from .env.local-supabase"; }
echo "2/3 Building and starting web app, API, worker and Redis..."
docker compose up --build -d
echo "3/3 Waiting for the API..."
for i in $(seq 60); do curl -fs http://localhost:8000/v1/health >/dev/null && break; sleep 2; done
echo; echo "Audio Lab is running: http://localhost:3000"
echo "Stop everything with: docker compose down && npx supabase stop"
