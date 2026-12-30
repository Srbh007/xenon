# syntax=docker/dockerfile:1
# Purpose: eg-sync images (P4-10). Multi-stage, static (CGO_ENABLED=0; the
# SQLite driver is pure Go), so the runtime images hold only our binaries.
#   target server       distroless/static nonroot: /server (+ /maintenance)
#   target maintenance  rclone image + /maintenance, for the daily job when
#                       EG_BACKUP_REMOTE copies backups off the server
# Both run as uid 65532 and work with a read-only root filesystem: the only
# writable path is the /data volume (database, -wal/-shm, backups/).
# Bases are pinned by digest (tag kept for humans); bump them on purpose.

FROM golang:1.27.5-alpine3.24@sha256:73ccbb50bd7aee45389a12248d61e76f144a841429551fd6208201b535b09868 AS build
WORKDIR /src
COPY go.mod go.sum ./
RUN go mod download && go mod verify
COPY cmd ./cmd
COPY internal ./internal
ARG VERSION=dev
ENV CGO_ENABLED=0 GOFLAGS=-trimpath
RUN go build -ldflags "-s -w -X main.version=${VERSION}" -o /out/server ./cmd/server \
 && go build -ldflags "-s -w" -o /out/maintenance ./cmd/maintenance \
 && mkdir -p /out/data/backups && chown -R 65532:65532 /out/data && chmod -R 700 /out/data

FROM gcr.io/distroless/static-debian12:nonroot@sha256:afa5c872c891853ca7fcf1f12c3edb23f7eeef36189728842dd51042ff57f7ab AS server
COPY --from=build /out/server /out/maintenance /
# Why copy an empty /data: a new named volume takes this owner (65532) and
# mode, so the nonroot user can write the database without a chown step.
COPY --from=build --chown=65532:65532 /out/data /data
USER 65532:65532
ENV EG_SYNC_DB_PATH=/data/eg-sync.db EG_SYNC_PORT=8081
VOLUME ["/data"]
EXPOSE 8081
HEALTHCHECK --interval=30s --timeout=5s --start-period=20s --retries=3 CMD ["/server", "healthcheck"]
ENTRYPOINT ["/server"]

FROM rclone/rclone:1.76.0@sha256:7cbeec24a44f206067597c0368be4de90ae19a64d5113c7d1938bd737a81e466 AS maintenance
COPY --from=build /out/maintenance /maintenance
USER 65532:65532
# rclone keeps its cache and lock files under HOME; /tmp is a tmpfs in compose.
ENV EG_SYNC_DB_PATH=/data/eg-sync.db HOME=/tmp
ENTRYPOINT ["/maintenance"]
