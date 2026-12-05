#!/usr/bin/env bash
# Boots a throwaway Postgres (with the Supabase stub + real migration) and a
# Redis, then runs the backend test-suite against them.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
PGBIN="${PGBIN:-$(ls -d /usr/lib/postgresql/*/bin 2>/dev/null | sort -V | tail -1)}"
tmp="$(mktemp -d)"; chmod 777 "$tmp"
as_pg() { if [ "$(id -u)" = 0 ]; then runuser -u postgres -- "$@"; else "$@"; fi; }
cleanup() { as_pg "$PGBIN/pg_ctl" -D "$tmp/data" stop -m immediate >/dev/null 2>&1 || true; kill "${redis_pid:-0}" 2>/dev/null || true; rm -rf "$tmp"; }
trap cleanup EXIT
as_pg "$PGBIN/initdb" -D "$tmp/data" -U postgres -A trust -E UTF8 --locale=C.UTF-8 >/dev/null
as_pg "$PGBIN/pg_ctl" -D "$tmp/data" -o "-k $tmp -p 54330 -c listen_addresses=''" -l "$tmp/pg.log" start >/dev/null
psql -h "$tmp" -p 54330 -U postgres -q -c "create database t"
psql -h "$tmp" -p 54330 -U postgres -d t -q -v ON_ERROR_STOP=1 -f "$root/supabase/tests/supabase_stub.sql"
for m in "$root"/supabase/migrations/*.sql; do psql -h "$tmp" -p 54330 -U postgres -d t -q -v ON_ERROR_STOP=1 -f "$m"; done
redis-server --port 6390 --save '' --appendonly no --daemonize no >/dev/null & redis_pid=$!
sleep 0.5
export DATABASE_URL="postgresql://postgres@/t?host=$tmp&port=54330"
export REDIS_URL="redis://localhost:6390/0"
export SIGNING_SECRET="test-secret"
export STORAGE_BACKEND=local
export LOCAL_STORAGE_DIR="$tmp/storage"
export PUBLIC_API_URL="http://testserver"
cd "$root/services/engine" && python -m pytest -q "$@"
