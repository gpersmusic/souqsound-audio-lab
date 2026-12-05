#!/usr/bin/env bash
# Runs the migration and RLS tests against a throwaway local Postgres (15+).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
PGBIN="${PGBIN:-$(ls -d /usr/lib/postgresql/*/bin 2>/dev/null | sort -V | tail -1)}"
tmp="$(mktemp -d)"
trap '"$PGBIN/pg_ctl" -D "$tmp/data" stop -m immediate >/dev/null 2>&1 || true; rm -rf "$tmp"' EXIT
"$PGBIN/initdb" -D "$tmp/data" -U postgres -A trust -E UTF8 --locale=C.UTF-8 >/dev/null
"$PGBIN/pg_ctl" -D "$tmp/data" -o "-k $tmp -p 54329 -c listen_addresses=''" -l "$tmp/log" start >/dev/null
run() { psql -h "$tmp" -p 54329 -U postgres -v ON_ERROR_STOP=1 -q "$@"; }
run -c "create database t"
run -d t -f "$here/supabase_stub.sql"
for m in "$here"/../migrations/*.sql; do run -d t -f "$m"; done
run -d t -f "$here/rls_test.sql"
