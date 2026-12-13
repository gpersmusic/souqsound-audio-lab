#!/usr/bin/env bash
# Installs or updates Souqsound Audio Lab on a fresh Ubuntu/Debian VPS
# (Hostinger KVM). Run as root, from the browser terminal in hPanel:
#
#   curl -fsSL https://raw.githubusercontent.com/gpersmusic/souqsound-audio-lab/main/scripts/deploy-hostinger.sh | bash
#
# The first run asks for the domain and the Supabase database password and
# writes /opt/souqsound-audio-lab/.env (readable by root only). Later runs pull
# the latest code and rebuild, keeping the .env and the uploaded audio.
set -euo pipefail

REPO_URL="${REPO_URL:-https://github.com/gpersmusic/souqsound-audio-lab.git}"
BRANCH="${BRANCH:-main}"
APP_DIR="${APP_DIR:-/opt/souqsound-audio-lab}"

say() { printf '\n\033[1;32m==> %s\033[0m\n' "$*"; }
die() { printf '\n\033[1;31mERROR: %s\033[0m\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "Run this as root (the hPanel browser terminal logs you in as root)."

# Answers come from the terminal even when this script is piped from curl.
# Strip bracketed-paste markers that some browser terminals add around pasted text.
clean() { local v="$1"; v="${v//$'\e[200~'/}"; v="${v//$'\e[201~'/}"; printf '%s' "$v"; }
ask() { local prompt="$1" var; read -r -p "$prompt" var < /dev/tty; clean "$var"; }
ask_secret() { local prompt="$1" var; read -r -s -p "$prompt" var < /dev/tty; echo > /dev/tty; clean "$var"; }

if ! command -v docker >/dev/null 2>&1 || ! docker compose version >/dev/null 2>&1; then
  say "Installing Docker"
  apt-get update -y
  apt-get install -y ca-certificates curl git
  curl -fsSL https://get.docker.com | sh
fi
for tool in git python3 openssl; do
  command -v "$tool" >/dev/null 2>&1 || { apt-get update -y && apt-get install -y git python3 openssl; break; }
done

# Security updates install by themselves every night, and fail2ban blocks addresses
# that keep failing to log in over SSH (10 minutes after 5 failures).
if ! dpkg -s unattended-upgrades fail2ban >/dev/null 2>&1; then
  say "Turning on automatic security updates and SSH brute-force protection"
  apt-get update -y
  DEBIAN_FRONTEND=noninteractive apt-get install -y unattended-upgrades fail2ban python3-systemd
fi
printf 'APT::Periodic::Update-Package-Lists "1";\nAPT::Periodic::Unattended-Upgrade "1";\n' > /etc/apt/apt.conf.d/20auto-upgrades
if [ ! -f /etc/fail2ban/jail.d/souqsound-sshd.local ]; then
  printf '[sshd]\nenabled = true\nbackend = systemd\nmaxretry = 5\nfindtime = 10m\nbantime = 10m\n' > /etc/fail2ban/jail.d/souqsound-sshd.local
  systemctl enable --now fail2ban >/dev/null 2>&1 || true
  systemctl restart fail2ban >/dev/null 2>&1 || true
fi

# Small plans (KVM 1: 4 GB RAM) need swap so the web build does not run out of memory.
if [ "$(swapon --show --noheadings | wc -l)" -eq 0 ]; then
  say "Adding 2 GB of swap"
  if fallocate -l 2G /swapfile 2>/dev/null || dd if=/dev/zero of=/swapfile bs=1M count=2048; then
    chmod 600 /swapfile && mkswap /swapfile && swapon /swapfile
    grep -q '^/swapfile ' /etc/fstab || echo '/swapfile none swap sw 0 0' >> /etc/fstab
  fi
fi

if [ -d "$APP_DIR/.git" ]; then
  say "Updating the code in $APP_DIR"
  git -C "$APP_DIR" fetch --depth 1 origin "$BRANCH"
  git -C "$APP_DIR" checkout -q -B "$BRANCH" FETCH_HEAD
else
  say "Downloading the code to $APP_DIR"
  git clone --depth 1 --branch "$BRANCH" "$REPO_URL" "$APP_DIR"
fi
cd "$APP_DIR"

if [ ! -f .env ]; then
  say "First install: a few questions"
  IP="$(curl -fsS4 https://api.ipify.org || hostname -I | awk '{print $1}')"
  DEFAULT_DOMAIN="${IP//./-}.sslip.io"
  echo "Domain for the app. Point its DNS A record to $IP first."
  echo "No domain yet? Press Enter to use $DEFAULT_DOMAIN (works right away)."
  DOMAIN="$(ask "Domain [$DEFAULT_DOMAIN]: ")"
  DOMAIN="${DOMAIN:-$DEFAULT_DOMAIN}"

  # Supabase URL and public anon key come from the committed template.
  # shellcheck disable=SC1091
  SUPABASE_URL="$(grep -E '^SUPABASE_URL=' .env.cloud-supabase | cut -d= -f2-)"
  SUPABASE_ANON_KEY="$(grep -E '^SUPABASE_ANON_KEY=' .env.cloud-supabase | cut -d= -f2-)"
  DB_TEMPLATE="$(grep -E '^DATABASE_URL=' .env.cloud-supabase | cut -d= -f2-)"

  echo "Supabase dashboard > Connect > Session pooler shows the host."
  DB_HOST="$(ask "Pooler host [aws-1-eu-west-3.pooler.supabase.com]: ")"
  DB_HOST="${DB_HOST:-aws-1-eu-west-3.pooler.supabase.com}"
  [[ "$DB_HOST" =~ ^[A-Za-z0-9.-]+\.supabase\.com$ ]] || die "That is not a pooler host (it should end in .supabase.com). Run again and press Enter at that question; the password comes next."
  DB_PASS="$(ask_secret "Supabase database password (hidden): ")"
  [ -n "$DB_PASS" ] || die "The database password is required."
  # Special characters (* @ : / ...) must be percent-encoded inside the URL.
  DB_PASS_ENC="$(DB_PASS="$DB_PASS" python3 -c 'import os,urllib.parse;print(urllib.parse.quote(os.environ["DB_PASS"],safe=""))')"
  DATABASE_URL="$(printf '%s' "$DB_TEMPLATE" | sed -e "s|YOUR-DB-PASSWORD|$DB_PASS_ENC|" -e "s|@[^:/]*:5432|@$DB_HOST:5432|")"

  umask 077
  cat > .env <<ENV
DOMAIN=$DOMAIN
SUPABASE_URL=$SUPABASE_URL
SUPABASE_ANON_KEY=$SUPABASE_ANON_KEY
DATABASE_URL=$DATABASE_URL
SIGNING_SECRET=$(openssl rand -hex 32)
MAX_UPLOAD_BYTES=1073741824
MAX_DURATION_SECONDS=1800
ENV
  umask 022
  echo "Saved $APP_DIR/.env"
fi

DOMAIN="$(grep -E '^DOMAIN=' .env | cut -d= -f2-)"

say "Building and starting (the first build takes 5 to 10 minutes)"
docker compose -f docker-compose.prod.yml --env-file .env up -d --build --remove-orphans

say "Checking the API"
for _ in $(seq 1 30); do
  if docker compose -f docker-compose.prod.yml exec -T api python -c \
      "import urllib.request,sys;sys.exit(0 if urllib.request.urlopen('http://localhost:8000/v1/health',timeout=5).status==200 else 1)" 2>/dev/null; then
    ok=1; break
  fi
  sleep 3
done
[ "${ok:-0}" = 1 ] || { docker compose -f docker-compose.prod.yml logs --tail 50 api; die "The API did not become healthy."; }
docker compose -f docker-compose.prod.yml exec -T api python -c \
  "import urllib.request;print(urllib.request.urlopen('http://localhost:8000/v1/health').read().decode())"

say "Plugins for the Downloads page"
bash scripts/fetch-plugins.sh || echo "Plugins not updated (see above); the site itself is up."

docker image prune -f >/dev/null || true

say "Done. Open https://$DOMAIN"
echo "In Supabase > Authentication > URL Configuration, set the Site URL to https://$DOMAIN"
echo "To update later, run this script again. Logs: cd $APP_DIR && docker compose -f docker-compose.prod.yml logs -f"
