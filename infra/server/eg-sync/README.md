# eg-sync on the VPS (P4-10)

Purpose: how eg-sync runs next to helium-services, and the few owner steps by hand.

## Layout
- Image `localhost/xenon-eg-sync:current` (distroless, uid 65532, read-only root), built on the
  server from `services/eg-sync/`. Service `eg-sync` in `services/eg-config/compose.eg.yml`,
  profile `sync`, on the internal network `eg_sync` (172.31.250.0/24). Only nginx
  (172.31.250.2, the `EG_SYNC_TRUSTED_PROXY`) can reach it; no published port.
- nginx: our `services/eg-config/nginx.conf.j2` is mounted over the vendored one. Its EG-SYNC
  block serves `https://EG_SYNC_DOMAIN` (body cap 17m) and is dropped while `EG_SYNC_DOMAIN`
  is empty. One certificate covers both names (deploy step 6 adds the sync name once).
- Data: volume `eg_sync_data` → `/data/eg-sync.db` and `/data/backups/`.

## Deploy
1. Run `infra/server/deploy.sh` once (helium-services).
2. Set `EG_SYNC_DOMAIN` in `services/eg-config/.env`; DNS of that name points at the VPS.
3. Copy `services/eg-sync/.env.example` to `.env` (secrets: `openssl rand -base64 64` / `32`),
   optional `maintenance.env.example` to `maintenance.env` (off-server backups).
4. `EG_SERVER_HOST=user@host bash infra/server/eg-sync/deploy.sh` (`--dry-run` first).
   On a failed health check it puts back the previous image and config by itself.

## Daily maintenance (cron 21:30 UTC = 03:00 IST, installed by the deploy)
`docker compose --profile sync run --rm eg-sync-maintenance`: 1 backup (VACUUM INTO, checked,
optional rclone copy, last 7 local copies kept) · 2 purge accounts deleted > 24 h · 3 expired
tokens, invites, old login_attempts · 4 objects below each vault's `min_epoch`. Output goes to
syslog (`journalctl -t eg-sync-maintenance`) with a last line `exit=N`; a failed run is
logged at `user.err`.

## Backups: what is encrypted
Local copies in `/data/backups/` are plain SQLite on the server disk (it holds only ciphertext,
wrapped keys and hashes, but emails and device names are readable). For the off-server copy,
make `EG_BACKUP_REMOTE` an rclone **crypt** remote over the bucket (`type = crypt`, its
passwords only in `maintenance.env`), so the bucket provider sees encrypted files only; a plain
remote stores them as they are. Set a 30-day lifecycle rule on the bucket.

## By hand
- Invite: `docker compose --profile sync exec eg-sync /server invite -email a@b.c`
- Restore a backup (stops sync for a minute):
  `docker compose --profile sync stop eg-sync`, then in a throwaway container with the volume
  mounted copy `/data/backups/eg-sync-<stamp>.db` to `/data/eg-sync.db` and delete
  `/data/eg-sync.db-wal` and `-shm`, then `docker compose --profile sync up -d eg-sync`.
  Devices that synced after the backup see a rollback, which Helium's checkpoint detects.
- After a rollback past a deploy that added a migration, the older maintenance image refuses the newer schema (`ErrSchemaMismatch`), so nightly backups stop. It shows in syslog at `user.err`: check `journalctl -p err -t eg-sync-maintenance` after any rollback, and redeploy or restore the matching backup.
