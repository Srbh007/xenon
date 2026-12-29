# P0-3 · How Helium's sync works, and the D13 decision

Source: Helium clone at commit `c52cabb` (patches/series lines 152–168). `P` = `patches/helium/core/sync/`; `C` = `chromium/` (the new files Helium adds next to its patches). Read-only audit, 30 Dec 2026.

## 1. Findings

**1.1 The engine hook (CustomSyncBackend).**
- `C/components/sync/engine/custom_sync_backend.h:16-25` defines a one-method interface: `CreateConnectionManager(CancelationSignal*)` returns a `ServerConnectionManager`.
- `P/engine-interface.patch:25-32` adds `EngineComponentsFactoryImpl::CreateForCustomBackend()`. Lines 76-81 send every sync request to the backend's connection manager. Lines 57-58 and 66-68 turn off Google auth (no access-token fetcher).
- `P/service-backends.patch` adds `SyncBackendType::kCustom` (lines 174-175) and these `SyncClient` hooks (lines 60-63):
  - `IsCustomSyncBackendConfigured`
  - `GetCustomSyncBackendStatus` (kEnabled / kFeatureDisabled / kProviderUnavailable / kReconciliationBlocked, lines 45-50)
  - `GetCustomSyncBackendNamespace`
  - `CreateCustomSyncBackend(Encryptor)`
- The namespace replaces the Gaia ID hash as the key for the profile's local transport data (lines 691-700).

**1.2 What runs under it.**
- `C/components/sync/engine/sync_vault/sync_vault_backend.h:18` adapts the vault to the hook.
- `sync_vault_connection_manager.h:31-33` answers each sync request from a `LoopbackServer`, using the vault's current head, and publishes the changes before it replies.
- `P/loopback-server-in-memory.patch:86-87` adds a `LoopbackServer()` with no file behind it. Lines 200-203 keep each entity's specifics as encoded bytes.
- **Vault store** (`sync_vault_store.h:51-52`): an encrypted journal of immutable commits, published by a conditional replace of one head object.
  - Commits are content-addressed objects (SHA-256 IDs, `sync_vault_limits.h:18-19`) with retention epochs.
  - Limits: 16 MB per object, 4 MB per commit.
  - Rollback and fork are caught against a local checkpoint that OSCrypt protects (`private_sync_prefs.h:21-22`, 54-56). A rollback or fork sets `BlockedReason::kIntegrityError`.
- **Encryption** is Helium's own: a 32-byte vault key and a cryptographer in `sync_vault_cryptographer.*`.
- **Transport contract** (`sync_vault_transport.h:42-75`): `ReadObject(id, max_bytes)`, `WriteObject(id, expected_revision | IF_ABSENT, data, retention_epoch)` and `CollectEpochsBefore(epoch)`. It needs read-after-write consistency, exact revisions and atomic conditional writes (a failed condition = kConflict).

**1.3 How a provider plugs in.**
- Extension API namespace: `chrome.syncVaultProvider`, behind the feature flag `ApiSyncVaultProvider`, which is off by default (`P/provider/api.patch:7`, 48-52).
- Permission: `syncVaultProvider`. It is MV3 only, cannot be optional and shows a management warning (api.patch:63-69, 103-105).
- Manifest key (`P/provider/manifest-handler.patch:7-9`, 82-88, 100-118): `"sync_vault_provider": { "api_version": 1, "account_key": { "reason": "<localized>" } }`.
- Functions and events (`C/chrome/common/extensions/api/sync_vault_provider.webidl:195-210`):
  - Functions: `respond(ProviderResponse)`, `notifyVaultChanged({vaultUuid})`, `notifyProviderStateChanged({state})`.
  - Events: `onConfigureRequested`, `onListVaultsRequested`, `onCreateVaultRequested`, `onReadObjectRequested`, `onWriteObjectRequested`, `onCollectEpochsRequested`, `onWrapKeyRequested`, `onUnwrapKeyRequested`, `onCancelRequested`.
  - Errors: webidl:9-20. Provider states: READY / AUTH_REQUIRED / OFFLINE / QUOTA_EXCEEDED.
- The API is **already event-driven**:
  - `sync_vault_provider_service.cc:40-42` sets a 2-minute request timeout.
  - Lines 405-437 hold a `ServiceWorkerKeepalive` only while a request is open.
  - webidl:29-33: "neither times out the request nor keeps the provider's service worker alive" while it waits for the user.
- The browser-side abstraction is the C++ interface `PrivateSyncProviderHost` (`C/chrome/browser/sync/private_sync/private_sync_provider_host.h:24-151`):
  - `Kind` has only `kExtension` (line 27-29).
  - Methods: Configure, ListVaults, CreateVault, Read/WriteObject, CollectEpochs, Wrap/UnwrapKey, CancelRequests and observers.
  - Its comment (line 22-23): "Desktop providers are extensions; other platforms can host providers differently."
- `PrivateSyncTransport` (`private_sync_transport.h:212-245`) turns the host into a blocking `SyncVaultTransport` on the sync sequence (`P/provider/transport.patch:7,15`).
- Wiring:
  - `P/provider/sync-client.patch:44-67` (ChromeSyncClient → coordinator).
  - Lines 130-131 and 139-142 (SyncServiceFactory).
  - `P/provider/coordinator.patch:64` (factory registration).
- **The only place the host is chosen:** `C/chrome/browser/sync/private_sync/private_sync_coordinator.cc:313-322` takes `SyncVaultProviderServiceFactory::GetForBrowserContext` when the flag is on.
- `P/provider/exclude-from-vault.patch:15-18` and 65-69 keep the provider extension and its storage out of sync.

**1.4 Per profile? Yes, at every layer.**
- `PrivateSyncCoordinator` is a profile-keyed service (coordinator.cc:307, `BuildRedirectedInIncognito`).
- Its configuration is in profile prefs: `helium.private_sync.configuration`, `.checkpoint` and `.blocked_reason` (`private_sync_prefs.h:20-24`, registered at `P/provider/profile-prefs.patch:16`).
- Each profile has its own provider extension install, vault, vault key and in-memory loopback server.

**1.5 Data types that sync** (`P/datatype-policy.patch:19-29`): AUTOFILL, AUTOFILL_PROFILE, BOOKMARKS, DEVICE_INFO, DICTIONARY, EXTENSIONS, EXTENSION_SETTINGS, HISTORY, HISTORY_DELETE_DIRECTIVES, NIGORI, PREFERENCES, PRIORITY_PREFERENCES, READING_LIST, SAVED_TAB_GROUP, SEARCH_ENGINES, SEND_TAB_TO_SELF, SESSIONS, THEMES, WEB_APPS.
- **PASSWORDS is missing**, because Helium turns off the password manager. Lines 75-82 limit the custom backend to this set.
- History is also capped by `history-expiration-threshold.patch`, and bookmark tombstones are collected by `bookmark-tombstone-collection.patch`.

## 2. D13 answer: option (a), done as a native provider host

**Recommendation.** Keep Helium's whole engine, vault store, crypto and coordinator. Replace only the *provider*: a C++ class that implements `PrivateSyncProviderHost` with a new `Kind::kEgNative`. All of these per-profile hosts are thin and share one browser-level `EgAccountService`, which:
- is owned by the browser process and keyed in Local State `eg.sync.state`
- holds the tokens and the account KEK
- makes the HTTPS calls to eg-sync.

**Why (a) and not (b).**
- (b) already exists in Helium (1.3), so "making it event-driven" adds nothing. Its cost is the shape of the design:
  - one extension install per profile, so 20–50 separate logins, which breaks F51
  - a service-worker wake (about 10–30 MB, an estimate to measure) on every sync cycle of every profile
  - with 20 profiles these wakes add spikes against the 1 GB budget (D6).
- (a) removes the extension process and gives one login for all profiles. The vault key never leaves C++.

**How much changes.**
- Engine: no code change. Helium's engine, sync_vault, loopback and service-backends stay as they are.
- Our new code is about 1–1.5k lines of C++, in **`sync/eg-sync-service.patch`**, split into 3 patches so each patch owns its own files (R3):
  1. `sync/eg-account-service.patch`: new `chrome/browser/eg/sync/eg_account_service.{h,cc}` (browser-wide; Local State prefs; Argon2id/HKDF login, refresh rotation; wraps and unwraps the vault key with the KEK), plus registration in `chrome/browser/browser_process_impl.cc` and `chrome/browser/prefs/browser_prefs.cc` (Local State).
  2. `sync/eg-provider-host.patch`: new `chrome/browser/eg/sync/eg_sync_provider_host.{h,cc}`; adds `kEgNative` to `private_sync_provider_host.h:27-29`; changes the host choice at `private_sync_coordinator.cc:313-322` to use the EG host first (this is in Helium's `provider/coordinator.patch` scope, so it goes in our patch that runs after it). Vault UUID = `eg_profile_id`; vault name = the profile name.
  3. `sync/eg-passwords-type.patch`: adds `PASSWORDS` to `CustomSyncSupportedTypes()` (the code from `datatype-policy.patch:19-29`).
- Keep `provider/api.patch` and `manifest-handler.patch`, but leave the flag `ApiSyncVaultProvider` off, so no extension can become a provider (less attack surface).
- `private-sync-page.patch` (series:342) can be reused for chrome://eg-account, or replaced by our page.

**Doc changes needed first (doc-first rule).**
- **architecture.md §4.2 and §5.2.** Helium's vault is an *object store*, not our namespace blobs. Replace `/v1/sync/{namespace}` with:
  - `GET/POST /v1/vaults`
  - `GET /v1/vaults/{uuid}/objects/{id}` → bytes + `ETag: <revision>`
  - `PUT …/objects/{id}` with `If-None-Match: *` (absent) or `If-Match: <revision>`, plus an optional `X-Retention-Epoch`
  - `POST /v1/vaults/{uuid}/collect {min_epoch}`
  - Limits: object ≤ 16 MB, id ≤ 64 B, revision ≤ 4096 B.
  - Our own chunking/manifest and per-blob AAD versioning become redundant. Helium's head + immutable commits + checkpoint already handle atomic publish and rollback detection.
- **Crypto §4.2, steps 1–5 stay** (passphrase → Argon2id → login_key + KEK; recovery key). `data_key` becomes the **KEK used for WrapKey/UnwrapKey** of each profile's 32-byte vault key. Step 6 (per-blob XChaCha) is dropped, because Helium's cryptographer encrypts each object.
- **§4.1 SyncState**: `highest_version` per namespace is replaced by Helium's per-profile checkpoint pref.

## 3. Risks

1. **One engine per profile is still needed.** Chromium's `SyncServiceImpl` and the in-memory `LoopbackServer` run in every profile that syncs. That RAM grows with the data (history and sessions are the largest) and must be measured in Phase 3. Mitigations: sync only active profiles, or delay sync for profiles that are not loaded. A profile that is not open costs nothing.
2. **PASSWORDS was never tested under Helium's custom backend.** Passwords need Nigori explicit encryption; the loopback server handles this for local sync, but it must be proven with an integration test.
3. **Helium churn.** sync/* is new (2026) and changes often. Our `kEgNative` patch touches `private_sync_coordinator.cc` and `private_sync_provider_host.h`, so rebase conflicts are likely. Keep our patch small and add an `upstream-watch` check.
4. **Threading.** `PrivateSyncTransport` blocks the sync sequence waiting on the UI thread (transport.h:210-211). `EgAccountService` HTTP must stay async on the UI/IO thread, and must not block it.
5. **Server semantics.** eg-sync must give atomic compare-and-set on the head object in SQLite (one transaction), and stable revisions. A bug here forks the vault, and the user sees `kIntegrityError`.
6. **The extension route stays in the binary** while it is flag-off. A test must check that the flag is off in our build.
