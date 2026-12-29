# Server deploy

Runs helium-services (see `services/eg-config/EG-NOTES.md`) on any Ubuntu 24.04 VPS.

## Server, once
- Docker Engine 27 or newer with the compose plugin (the compose file enables IPv6), and `rsync`.
- A deploy user with an SSH key, in the `docker` group, that can write `/opt/xenon` and
  `/opt/xenon-backups` (create both and `chown` them to that user).
- DNS for your service domain (e.g. svc.example.com) pointing at the VPS.
- Only ports 80, 443 and SSH open.
- On a 2 GB VPS add swap (e.g. 2 GB): the images are built on the server.

## Your machine
`bash`, `ssh`, `rsync`, `curl`, `timeout`. Git Bash on Windows has no `rsync`: run from WSL or
install it. Copy `services/eg-config/.env.example` to `services/eg-config/.env` (LF) and fill it in.

## Deploy
    EG_SERVER_HOST=deploy@svc.example.com bash infra/server/deploy.sh --dry-run
    EG_SERVER_HOST=deploy@svc.example.com bash infra/server/deploy.sh

`--dry-run` prints every step and runs nothing. `EG_SERVER_DIR` changes the remote folder.
Steps: ssh check, dated backup, copy, prepare, `setup.sh` (first run) or build and up, then up to
60 s of `/connectivitycheck`. A failure in the copy or later restores the backup, rebuilds and
exits 1. A failed first deploy stops the containers.

## Limits
- Certificates (`eg-services/private/`) and the `acme.sh` volume are not in the backup; volume
  names are listed in `volumes.txt`. Certificates can be issued again.
- Old backups are not deleted: clear `/opt/xenon-backups` from time to time.
