#!/usr/bin/env bash
# Purpose: deploy helium-services plus our override to any Ubuntu 24.04 VPS with Docker.
# Usage: EG_SERVER_HOST=user@host bash infra/server/deploy.sh [--dry-run]
# Optional: EG_SERVER_DIR (remote folder, default /opt/xenon). Settings: services/eg-config/.env
set -euo pipefail

DRY_RUN=0
for arg in "$@"; do
  case "$arg" in
    --dry-run) DRY_RUN=1 ;;
    *) echo "unknown argument: $arg" >&2; exit 2 ;;
  esac
done

die() { echo "ERROR: $*" >&2; exit 1; }
step() { echo; echo "== $*"; }

HOST="${EG_SERVER_HOST:-}"
DIR="${EG_SERVER_DIR:-/opt/xenon}"
[ -n "$HOST" ] || die "EG_SERVER_HOST is not set"
# Why: these values reach ssh and a remote shell, so only plain characters are allowed.
[[ "$HOST" =~ ^[A-Za-z0-9_][A-Za-z0-9._@-]*$ ]] || die "EG_SERVER_HOST has unexpected characters"
[[ "$DIR" =~ ^/[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*$ ]] || die "EG_SERVER_DIR must be a plain absolute path"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ENV_FILE="$ROOT/services/eg-config/.env"
# Why: a dry run must work on a fresh clone that has no .env yet.
if [ "$DRY_RUN" = 1 ] && [ ! -f "$ENV_FILE" ]; then ENV_FILE="$ENV_FILE.example"; fi
[ -f "$ENV_FILE" ] || die "missing $ENV_FILE (copy .env.example and fill it in)"

# Why: read single keys instead of sourcing, so the local file is never executed.
env_value() { sed -n "s/^$1=//p" "$ENV_FILE" | tail -n 1 | tr -d '\r'; }
DOMAIN="$(env_value SERVICES_HOSTNAME)"
[[ "$DOMAIN" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ ]] || die "SERVICES_HOSTNAME is missing or invalid in $ENV_FILE"

if [ "$DRY_RUN" = 0 ]; then
  if grep -q $'\r' "$ENV_FILE"; then die "$ENV_FILE has CRLF line endings; save it with LF"; fi
  case "$DOMAIN" in *.example.com|*.invalid) die "SERVICES_HOSTNAME is still a placeholder" ;; esac
  [ -n "$(env_value HMAC_SECRET)" ] || die "HMAC_SECRET is empty"
  [ -n "$(env_value SSL_CERT_EMAIL)" ] || die "SSL_CERT_EMAIL is empty"
  for tool in ssh rsync curl timeout; do
    command -v "$tool" >/dev/null || die "$tool is not installed on this machine"
  done
fi

SSH_OPTS=(-o BatchMode=yes -o ConnectTimeout=10 -o ServerAliveInterval=15 -o ServerAliveCountMax=4)
STAMP="$(date -u +%Y%m%d-%H%M%S)"
BACKUP="$DIR-backups/$STAMP"

# Runs the script given on stdin on the server. $1 = time limit in seconds; the rest are its arguments.
remote() {
  local limit="$1"; shift
  if [ "$DRY_RUN" = 1 ]; then
    echo "[dry-run] timeout $limit ssh ${SSH_OPTS[*]} $HOST bash -s -- $*"
    sed 's/^/[dry-run]     /'
  else
    timeout "$limit" ssh "${SSH_OPTS[@]}" "$HOST" bash -s -- "$@"
  fi
}

# Copies one folder to the server. $1 = folder name under services/; the rest are extra rsync options.
copy() {
  local name="$1"; shift
  # Why: eg-config holds .env with HMAC_SECRET, so it is never world-readable, even for a moment.
  local mode=Du=rwx,Dgo=rx,Fu=rw,Fgo=r
  [ "$name" = eg-config ] && mode=D700,F600
  local cmd=(timeout 600 rsync -rltz --delete --timeout=60 --chmod=$mode
    -e "ssh ${SSH_OPTS[*]}" "$@" "$ROOT/services/$name/" "$HOST:$DIR/services/$name/")
  if [ "$DRY_RUN" = 1 ]; then echo "[dry-run] ${cmd[*]}"; else "${cmd[@]}"; fi
}

# Why 204 exactly: a redirect or a parking page must not count as healthy.
healthy() {
  local url="https://$DOMAIN/connectivitycheck" end
  if [ "$DRY_RUN" = 1 ]; then
    echo "[dry-run] poll for 60 s: curl -s -o /dev/null -w '%{http_code}' --max-time 5 $url (expect 204)"
    return 0
  fi
  end=$((SECONDS + 60))
  while [ "$SECONDS" -lt "$end" ]; do
    if [ "$(curl -s -o /dev/null -w '%{http_code}' --max-time 5 "$url" || true)" = 204 ]; then
      # Why: nginx answers /connectivitycheck alone, so also fail if any container is crash-looping.
      bad="$(timeout 30 ssh "${SSH_OPTS[@]}" "$HOST" "cd '$DIR/services/eg-services' && COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml docker compose ps --status restarting --status exited -q" </dev/null || echo ssh-failed)"
      [ -z "$bad" ] && return 0
      echo "unhealthy containers: $bad" >&2
      return 1
    fi
    sleep 3
  done
  return 1
}

rollback() {
  step "ROLLBACK: restore $BACKUP"
  # Why --build: "up -d" alone would keep running the newly built (broken) images.
  # Why exclude private/: it holds root-owned certificates that a deploy never changes.
  remote 1800 "$DIR" "$BACKUP" <<'REMOTE' || die "rollback failed; restore by hand from $BACKUP"
set -euo pipefail
export COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml
if [ -d "$2/services" ]; then
  rsync -a --delete --exclude=private/ "$2/services/" "$1/services/"
  cd "$1/services/eg-services"
  docker compose up -d --build </dev/null
else
  echo "first deploy: nothing to restore, stopping the containers"
  cd "$1/services/eg-services"
  docker compose down </dev/null
fi
REMOTE
  # Why: say plainly whether the restore itself came back up.
  if healthy; then echo "rollback: service healthy again"; else echo "rollback: service still unhealthy, check by hand" >&2; fi
}

fail() {
  echo "ERROR: $*" >&2
  rollback
  exit 1
}

step "1/6 ssh check"
remote 60 "$DIR" <<'REMOTE'
set -euo pipefail
docker compose version
command -v rsync >/dev/null
mkdir -p "$1/services" "$1-backups"
test -w "$1/services" && test -w "$1-backups"
REMOTE

step "2/6 backup to $BACKUP"
remote 300 "$DIR" "$BACKUP" <<'REMOTE'
set -euo pipefail
# Why: the compose config and .env contain the HMAC secret.
umask 077
mkdir -p "$2"
docker volume ls > "$2/volumes.txt"
if [ -f "$1/services/eg-services/compose.yml" ]; then
  rsync -a --exclude=private/ "$1/services/" "$2/services/"
  cd "$1/services/eg-services"
  COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml docker compose config > "$2/compose-config.yml"
else
  echo "no earlier deployment"
fi
# Why: backups are kept 30 days (architecture 6.3), so deleted accounts in them expire.
find "$1-backups" -mindepth 1 -maxdepth 1 -type d -mtime +30 -exec rm -rf {} +
REMOTE

step "3/6 copy services/eg-services and services/eg-config"
copy eg-services --exclude=/.env --exclude=/private/ --exclude=/svc/extension-proxy/target/ \
  --exclude=/svc/minidumpster/data/ || fail "copy of eg-services failed"
copy eg-config || fail "copy of eg-config failed"

step "4/6 prepare files on the server"
remote 120 "$DIR" <<'REMOTE' || fail "preparing files failed"
set -euo pipefail
chmod 600 "$1/services/eg-config/.env"
ln -sfn ../eg-config/.env "$1/services/eg-services/.env"
# Why: the executable bit is lost on Windows and the containers run these scripts directly.
find "$1/services/eg-services" -path '*/private' -prune -o -type f -name '*.sh' -exec chmod 755 {} +
REMOTE

step "5/6 first run: setup.sh; later runs: build and up"
# Why "sh", not "bash": setup.sh relies on an alias, which bash ignores in scripts.
# Why sed: setup.sh traces with "set -x", which would print the HMAC secret.
remote 1800 "$DIR" <<'REMOTE' || fail "build or start failed"
set -euo pipefail
export COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml
cd "$1/services/eg-services"
if [ -f "$1/.eg-setup-done" ]; then
  docker compose build </dev/null
  docker compose up -d </dev/null
else
  sh setup.sh </dev/null 2>&1 | sed -u 's/\(HMAC_SECRET=\).*/\1***/'
  touch "$1/.eg-setup-done"
fi
REMOTE

step "6/6 health check https://$DOMAIN/connectivitycheck"
healthy || fail "health check failed"

if [ "$DRY_RUN" = 1 ]; then
  step "on failure of steps 3-6 (shown only)"
  rollback
  echo
  echo "dry run finished: nothing was run or changed"
else
  echo "deploy OK (backup: $BACKUP)"
fi
