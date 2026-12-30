#!/usr/bin/env bash
# Purpose: deploy eg-sync (P4-10) next to helium-services on the VPS: back up (files, images,
# an online copy of the database), copy, build, start, add the sync name to the certificate once,
# install the daily maintenance cron, then health-check and roll back on any failure.
# Usage: EG_SERVER_HOST=user@host bash infra/server/eg-sync/deploy.sh [--dry-run]
# Needs: infra/server/deploy.sh has run once (helium-services up, .eg-setup-done on the server).
# Settings: services/eg-config/.env (SERVICES_HOSTNAME, EG_SYNC_DOMAIN), services/eg-sync/.env
# (eg-sync secrets), optional services/eg-sync/maintenance.env (off-server backup target).
# Same patterns as infra/server/deploy.sh: values are read, never sourced; every remote step has
# a time limit; the database is never restored automatically (migrations only add, rule G6, so
# the previous image runs on the newer schema); the backup path is printed for a manual restore.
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

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
CFG_ENV="$ROOT/services/eg-config/.env"
SYNC_ENV="$ROOT/services/eg-sync/.env"
# Why: a dry run must work on a fresh clone that has no .env files yet.
if [ "$DRY_RUN" = 1 ]; then
  [ -f "$CFG_ENV" ] || CFG_ENV="$ROOT/services/eg-config/.env.example"
  [ -f "$SYNC_ENV" ] || SYNC_ENV="$ROOT/services/eg-sync/.env.example"
fi
[ -f "$CFG_ENV" ] || die "missing $CFG_ENV"
[ -f "$SYNC_ENV" ] || die "missing $SYNC_ENV (copy services/eg-sync/.env.example and fill it in)"

# Why: read single keys instead of sourcing, so the local files are never executed.
env_value() { sed -n "s/^$2=//p" "$1" | tail -n 1 | tr -d '\r'; }
SVC_DOMAIN="$(env_value "$CFG_ENV" SERVICES_HOSTNAME)"
SYNC_DOMAIN="$(env_value "$CFG_ENV" EG_SYNC_DOMAIN)"
if [ "$DRY_RUN" = 1 ] && [ -z "$SYNC_DOMAIN" ]; then SYNC_DOMAIN="sync.example.com"; fi
[[ "$SVC_DOMAIN" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ ]] || die "SERVICES_HOSTNAME is missing or invalid in $CFG_ENV"
[[ "$SYNC_DOMAIN" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ ]] || die "EG_SYNC_DOMAIN is missing or invalid in $CFG_ENV"
[ "$SYNC_DOMAIN" != "$SVC_DOMAIN" ] || die "EG_SYNC_DOMAIN must differ from SERVICES_HOSTNAME"

if [ "$DRY_RUN" = 0 ]; then
  for f in "$CFG_ENV" "$SYNC_ENV"; do
    if grep -q $'\r' "$f"; then die "$f has CRLF line endings; save it with LF"; fi
  done
  case "$SYNC_DOMAIN" in *.example.com|*.invalid) die "EG_SYNC_DOMAIN is still a placeholder" ;; esac
  # Lengths only: the values are never printed. eg-sync re-checks them at start-up.
  jwt="$(env_value "$SYNC_ENV" EG_SYNC_JWT_SECRET)"; pre="$(env_value "$SYNC_ENV" EG_SYNC_PRELOGIN_SECRET)"
  [ "${#jwt}" -ge 32 ] || die "EG_SYNC_JWT_SECRET is missing or shorter than 32 characters"
  [ "${#pre}" -ge 32 ] || die "EG_SYNC_PRELOGIN_SECRET is missing or shorter than 32 characters"
  [ "$jwt" != "$pre" ] || die "EG_SYNC_JWT_SECRET and EG_SYNC_PRELOGIN_SECRET must differ"
  case "$jwt$pre" in *change-me*|*"<"*) die "eg-sync secrets are still the .env.example placeholders" ;; esac
  unset jwt pre
  for tool in ssh rsync curl timeout; do
    command -v "$tool" >/dev/null || die "$tool is not installed on this machine"
  done
fi

VERSION="$(git -C "$ROOT" rev-parse --short=12 HEAD 2>/dev/null || echo dev)"
[[ "$VERSION" =~ ^[A-Za-z0-9._-]+$ ]] || VERSION=dev
SSH_OPTS=(-o BatchMode=yes -o ConnectTimeout=10 -o ServerAliveInterval=15 -o ServerAliveCountMax=4)
STAMP="$(date -u +%Y%m%d-%H%M%S)"
BACKUP="$DIR-backups/eg-sync-$STAMP"

# Runs the script given on stdin on the server. $1 = time limit in seconds; the rest are its arguments.
# Every script starts in the compose folder with both compose files and the sync profile.
remote() {
  local limit="$1"; shift
  local prelude='set -euo pipefail; export COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml COMPOSE_PROFILES=sync; cd "$1/services/eg-services";'
  if [ "$DRY_RUN" = 1 ]; then
    echo "[dry-run] timeout $limit ssh ${SSH_OPTS[*]} $HOST bash -s -- $*"
    sed 's/^/[dry-run]     /'
  else
    { echo "$prelude"; cat; } | timeout "$limit" ssh "${SSH_OPTS[@]}" "$HOST" bash -s -- "$@"
  fi
}

# Copies one folder to the server. Both folders hold env files with secrets: never world-readable.
copy() {
  local name="$1"; shift
  local cmd=(timeout 600 rsync -rltz --delete --timeout=60 --chmod=D700,F600
    -e "ssh ${SSH_OPTS[*]}" "$@" "$ROOT/services/$name/" "$HOST:$DIR/services/$name/")
  if [ "$DRY_RUN" = 1 ]; then echo "[dry-run] ${cmd[*]}"; else "${cmd[@]}"; fi
}

# Healthy = eg-sync answers 200 {"status":"ok"} through the edge AND helium-services still
# answers 204 (nginx was maybe recreated).
healthy() {
  local sync_url="https://$SYNC_DOMAIN/health" svc_url="https://$SVC_DOMAIN/connectivitycheck" end body
  if [ "$DRY_RUN" = 1 ]; then
    echo "[dry-run] poll for 90 s: curl $sync_url (expect 200 and \"status\":\"ok\") and $svc_url (expect 204)"
    return 0
  fi
  end=$((SECONDS + 90))
  while [ "$SECONDS" -lt "$end" ]; do
    body="$(curl -s --max-time 5 -w '\n%{http_code}' "$sync_url" || true)"
    if [ "${body##*$'\n'}" = 200 ] && [[ "$body" == *'"status":"ok"'* ]] &&
       [ "$(curl -s -o /dev/null -w '%{http_code}' --max-time 5 "$svc_url" || true)" = 204 ]; then
      return 0
    fi
    sleep 3
  done
  return 1
}

rollback() {
  step "ROLLBACK: restore $BACKUP (the database is left as it is; see the note below)"
  remote 900 "$DIR" "$BACKUP" <<'REMOTE' || die "rollback failed; restore by hand from $BACKUP"
if [ -d "$2/eg-config" ]; then rsync -a --delete "$2/eg-config/" "$1/services/eg-config/"; fi
if [ -d "$2/eg-sync" ]; then rsync -a --delete "$2/eg-sync/" "$1/services/eg-sync/"; fi
if [ -f "$2/had-image" ]; then
  docker image tag localhost/xenon-eg-sync:previous localhost/xenon-eg-sync:current
  docker image tag localhost/xenon-eg-sync-maintenance:previous localhost/xenon-eg-sync-maintenance:current || true
  docker compose up -d --no-build --force-recreate eg-sync </dev/null
else
  echo "first eg-sync deploy: nothing to restore, stopping eg-sync"
  docker compose rm -s -f eg-sync </dev/null || true
fi
docker compose up -d --no-build --force-recreate --no-deps nginx </dev/null
rm -f "$1/.eg-sync-nginx.sha"
REMOTE
  if healthy; then echo "rollback: eg-sync healthy again"; else echo "rollback: still unhealthy, check by hand" >&2; fi
  echo "database backup (online copy, if eg-sync was running): eg_sync_data volume, backups/ folder, stamp $STAMP"
}

fail() {
  echo "ERROR: $*" >&2
  rollback
  exit 1
}

step "1/8 ssh check"
remote 60 "$DIR" <<'REMOTE' || die "server not ready"
docker compose version
command -v rsync >/dev/null
test -f "$1/.eg-setup-done" || { echo "run infra/server/deploy.sh first (helium-services is not set up)" >&2; exit 1; }
mkdir -p "$1/services/eg-sync" "$1-backups"
REMOTE

step "2/8 backup to $BACKUP"
remote 1200 "$DIR" "$BACKUP" <<'REMOTE' || die "backup failed; nothing was changed"
umask 077
mkdir -p "$2"
rsync -a "$1/services/eg-config/" "$2/eg-config/"
if [ -f "$1/services/eg-sync/Dockerfile" ]; then rsync -a "$1/services/eg-sync/" "$2/eg-sync/"; fi
if docker image inspect localhost/xenon-eg-sync:current >/dev/null 2>&1; then
  docker image tag localhost/xenon-eg-sync:current localhost/xenon-eg-sync:previous
  docker image tag localhost/xenon-eg-sync-maintenance:current localhost/xenon-eg-sync-maintenance:previous || true
  touch "$2/had-image"
  # Online copy of the live database into the volume's backups/ folder (VACUUM INTO, checked).
  docker compose run --rm --no-deps eg-sync-maintenance -only backup </dev/null
fi
# Why: backups are kept 30 days (architecture 6.3), so deleted accounts in them expire.
find "$1-backups" -mindepth 1 -maxdepth 1 -type d -name 'eg-sync-*' -mtime +30 -exec rm -rf {} +
REMOTE

step "3/8 copy services/eg-sync and services/eg-config"
copy eg-sync --exclude='*.db' --exclude='*.db-*' --exclude=/backups/ || fail "copy of eg-sync failed"
copy eg-config || fail "copy of eg-config failed"

step "4/8 build eg-sync $VERSION"
remote 1800 "$DIR" "$VERSION" <<'REMOTE' || fail "build failed"
docker compose build --build-arg VERSION="$2" eg-sync eg-sync-maintenance </dev/null
REMOTE

step "5/8 start eg-sync; recreate nginx only if its config changed"
remote 300 "$DIR" <<'REMOTE' || fail "start failed"
docker compose up -d --no-build eg-sync </dev/null
# Why a stamp: compose can't see edits inside a mounted file, and recreating nginx drops
# connections for a moment, so it happens only when the template or the overrides changed.
sum="$(cat ../eg-config/nginx.conf.j2 ../eg-config/compose.eg.yml ../eg-config/.env | sha256sum | cut -d' ' -f1)"
if [ "$(cat "$1/.eg-sync-nginx.sha" 2>/dev/null || true)" != "$sum" ]; then
  docker compose up -d --no-build --force-recreate --no-deps nginx </dev/null
  echo "$sum" > "$1/.eg-sync-nginx.sha"
fi
REMOTE

step "6/8 certificate: add $SYNC_DOMAIN to the edge certificate (once per name)"
# Same commands as upstream setup.sh, with the sync name added; acme.sh keeps renewing both names.
remote 600 "$DIR" "$SVC_DOMAIN" "$SYNC_DOMAIN" <<'REMOTE' || fail "certificate step failed (does DNS for the sync name point here?)"
flag="$1/.eg-sync-cert-$3"
if [ ! -f "$flag" ]; then
  docker compose exec -T acme.sh --issue -w /webroot/ --keylength ec-384 --server letsencrypt \
    -d "$2" -d "$3" --force </dev/null
  docker compose exec -T acme.sh --install-cert --fullchain-file /certs/fullchain.pem \
    --key-file /certs/private.key -d "$2" </dev/null
  touch "$flag"
fi
REMOTE

step "7/8 daily maintenance cron (03:00 IST = 21:30 UTC)"
remote 60 "$DIR" <<'REMOTE' || fail "cron install failed"
[ "$(date +%Z)" = UTC ] || echo "WARNING: server time zone is $(date +%Z), not UTC; the job will not run at 03:00 IST" >&2
mark="# xenon-eg-sync-maintenance"
# Why capture first: "| logger" would hide the job's exit code. Output and "exit=N" go to syslog;
# a failed run is logged at user.err so it stands out. (No "%" here: cron treats it as a newline.)
line="30 21 * * * cd $1/services/eg-services && out=\$(COMPOSE_FILE=compose.yml:../eg-config/compose.eg.yml COMPOSE_PROFILES=sync timeout 3600 docker compose run --rm --no-deps eg-sync-maintenance 2>&1); rc=\$?; if [ \$rc -eq 0 ]; then pri=user.info; else pri=user.err; fi; { echo \"\$out\"; echo \"exit=\$rc\"; } | logger -p \$pri -t eg-sync-maintenance $mark"
{ crontab -l 2>/dev/null | grep -vF "$mark" || true; echo "$line"; } | crontab -
REMOTE

step "8/8 health check https://$SYNC_DOMAIN/health"
healthy || fail "health check failed"

if [ "$DRY_RUN" = 1 ]; then
  step "on failure of steps 3-8 (shown only)"
  rollback
  echo
  echo "dry run finished: nothing was run or changed"
else
  echo "eg-sync deploy OK ($VERSION; backup: $BACKUP)"
fi
