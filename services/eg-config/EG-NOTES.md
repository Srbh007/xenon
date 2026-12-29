# EG notes: helium-services

## What we run
`services/eg-services/` is a vendored copy of https://github.com/imputnet/helium-services:
its own nginx + acme.sh TLS edge on 80/443, the extension proxy (twice, one as backup) and
the uBlock list mirror. Paths are listed in `docs/architecture.md` §5.3.

## What we change
Nothing inside `services/eg-services/`, so a re-sync never loses our work. Everything of ours
is in `services/eg-config/`:
- `compose.eg.yml`: memory limits (960 MB total), log rotation, nginx healthcheck.
- `.env.example`: settings template. The real `.env` is never committed.

On the server only, `infra/server/deploy.sh` links `eg-services/.env` to `../eg-config/.env`
(upstream `setup.sh` reads `./.env`) and makes `*.sh` executable (the bit is lost on Windows).
Certificates are created in `eg-services/private/` (ignored by upstream).

## Licence (AGPL-3.0, section 13)
helium-services is AGPL-3.0 (`services/eg-services/LICENSE`) and users reach it over the
network. The source we run is the commit recorded as `helium_services_commit` in
`browser/upstream.lock`, from https://github.com/imputnet/helium-services, unmodified.
If we ever modify it, we must offer our modified source to its users.

## Component server
`/com` is proxied by nginx to Helium's component server (components.helium.computer) for now,
so components are signed with Helium's keys. Our own keys are later work (P0-9 open item).
The nginx container also downloads dictionaries from chromium.googlesource.com.
