# P0-9 · DRM (Widevine/VMP), Helium hosts, updater and network allowlist (D14, §8)

Checked 2026-12-30. Read-only research. Local Helium clone at `c52cabb` (Chromium 159.0.8154.112).

## 1. Widevine and VMP
- **What VMP is:** on Windows and macOS the Widevine CDM checks that the browser binary carries a VMP signature. It is a `.sig` file next to `chrome.exe` and `chrome.dll`, signed through a Google-authorized chain. Linux has no VMP.
- **castLabs EVS has two routes:**
  1. **Free EVS:** you sign up with `python -m castlabs_evs.account signup`, and it is free. It officially covers only **castLabs "Electron for Content Security" builds**.
  2. **Custom Chromium/Electron:** this needs castLabs' commercial **Widevine 3PL** VMP certification. It includes an audit, and you contact `3pl@castlabs.com`. Pricing is **quote-only**, with no public price. Google must approve the browser and a Widevine licence agreement must be in place. Development and production VMP certificates are issued separately.
- **Helium does it:** `signing.py` runs `python -m castlabs_evs.vmp -n sign --intermediate chrome.dll`, then `sign chrome.exe chrome.exe.sig`.
  - This runs **after** Authenticode signing; on Windows, VMP must come after code signing.
  - The account comes from `EVS_ACCOUNT_NAME`/`EVS_PASSWD`. Helium therefore has an EVS account that castLabs enabled for a non-Electron Chromium (the 3PL path).
  - VMP signs the binary, not the publisher. Every release must be VMP-signed again.
- **Allowed for a private or company browser?** There is no rule against it. Access is granted case by case by castLabs and Google, and small or indie browsers have been refused in the past (Metastream, 2019).
  - We'd apply as a company with a legal entity, describe the browser, and accept the 3PL terms and audit.
  - Do **not** reuse Helium's EVS account or signatures. They are tied to their binaries, and the EVS rules forbid sharing.
- **Without VMP (or with VMP but software L3 only):**
  - The CDM still loads.
  - **Netflix:** errors on many titles (license/M7701-style), or at best 720p. Most premium services refuse licences to unverified clients.
  - **Prime Video:** SD (≈480p), or an "HD not supported" message.
  - Disney+, Hotstar and similar services usually fail outright.
  - Even with VMP, desktop Chromium Widevine is L3, so Netflix caps at 720p–1080p. 4K needs Edge with PlayReady or hardware DRM.
- **Codec licence note (from Helium's components README):** the Widevine CRX **must be downloaded from Google's URLs**, because the CDM's codec licences only cover Google's distribution. Helium's component server therefore returns Google's own download URLs, and only when the user has consented (`_consent: "1"`).

## 2. Hosts the Widevine component updater contacts
- Stock Chromium: `update.googleapis.com/service/update2/json` (CUP-signed check). The Widevine app id is `oimompecagnajdejgnnjijobebaeigek`.
- **Helium:** the check goes to **its component server** (`components.helium.computer/`, or `<self-hosted services URL>/com`). That server asks Google server-side and passes on only the `https://` download URLs.
- **The browser then downloads the CRX directly from Google.** A live check on 2026-12-30 for Widevine 4.10.3112.0 on win64 (≈ 23 MB) returned:
  - `https://edgedl.me.gvt1.com/edgedl/release2/chrome_component/…`
  - `https://dl.google.com/release2/chrome_component/…`
  - `https://www.google.com/dl/release2/chrome_component/…`
  - (plus the same hosts over `http://`, which Helium filters out)
- Licence and provisioning requests then go to each streaming site's own licence server. Those count as "sites the user opens", not allowlist entries.

## 3. Helium hosts found in code (local clone plus helium-services)
- **Translate backend:** `patches/helium/core/translate/*.patch` has **no remote translate host**.
  - It adds a `TranslationProvider` API (`helium.translate.provider` pref) with **on-device** providers: `kDownload` models or `kSystemSettings`.
  - The models are **Bergamot / Firefox Translations** packs, served as components `translation-<from>-<to>` by the **component server**.
  - Only the *server* fetches upstream from `firefox.settings.services.mozilla.com` and `firefox-settings-attachments.cdn.mozilla.net`. The browser never contacts Mozilla.
  - So F9's translate host = **our component server** (eg-services `/com`).
- **Component updates:** `component-updates.patch` disables `update.googleapis.com` (domain-substitution `trk:` markers) and points at `helium::GetComponentUpdateURL()`.
  - Default: `https://components.helium.computer/`. With a self-hosted services URL: `<url>/com`. The `--custom-component-server-url` switch also works.
  - Responses are CUP-checked against `kCupPublicKey`. Components are pinned through `IsSignedByHelium(public_key_hash)`, and CRLSet is pinned with `kOpenCRLSetPublicKeySHA256`.
  - That server serves: CRLSet (opencrlset), translation models, uBlock CRX, PKI metadata, SSL-error-assistant (proxied from Google), and Widevine (consent-gated redirect to Google).
- **Other Helium hosts we must replace:**
  - `services.helium.imput.net`: services base for `/ext/` (extension proxy), `/dict/` (spellcheck), bangs and filters
  - `updates.helium.computer/win/appcast.xml`: browser updates
  - `crash.helium.computer/crash`: crash reports
  - `helium.computer`: extension-download ping domain
  - `pgo.helium.computer`: build time only, not the browser

## 4. Windows updater = WinSparkle (confirmed)
- `gh api repos/imputnet/helium-windows/git/trees/main?recursive=1` lists `patches/helium/windows/updater/winsparkle-{api-extensions,drop-3rdparty-deps,headless-ui,no-autolink}.patch`. The local clone has `chrome/updater/winsparkle.gni`, `chrome/browser/win/winsparkle_glue.cc` and `chrome/installer/helium_update_helper/`.
- **Appcast signature:**
  - Each appcast `<enclosure>` carries a Sparkle **EdDSA (Ed25519) `sparkle:edSignature`** over the installer, plus its length.
  - WinSparkle checks it against `win_sparkle_set_eddsa_public_key(WINSPARKLE_ED_KEY)` (GN `winsparkle_ed_key`).
  - The feed XML itself is **not** signed; it is only protected by HTTPS.
- **Second check in `helium_update_helper/payload_verifier.cc`:** `WinVerifyTrust` must pass **and** either the signer's O= must equal `winsparkle_authenticode_org` **or** `ED25519_verify` must pass. This lets either key rotate without breaking updates (see p0-signing.md).
- Our CI must hold the Ed25519 private key (AWS Secrets Manager) and sign each installer for the appcast. That matches architecture §5.4.

## 5. Hosts to add to `tests/network/allowlist.json`
| Host | Reason | When |
|---|---|---|
| `<eg-services domain>` (paths `/com`, `/ext/`, `/dict/`, bangs, filters) | Our self-hosted helium-services. Component updates (CRLSet, uBlock, PKI metadata, SSL error assistant), translation models (F9), extension proxy, spellcheck | Idle (component checks at startup and about every 5 h), plus on use |
| `<eg update CDN domain>` (`/stable/appcast.xml`, `/beta/appcast.xml`, `/releases/…`) | WinSparkle appcast and installer | Every `winsparkle_check_interval` (3600 s default) |
| `<eg-sync domain>` | Sync (our service) | When signed in |
| `dns.quad9.net` | Secure DNS (D9) | Always |
| `api.pwnedpasswords.com` | k-anonymity leaked-password check (F28) | After each successful sign-in or password save while the leaked-password setting is on (default on); GET /range/<5 hex chars> only |
| `edgedl.me.gvt1.com` | Widevine CRX download (Google CDN, codec-licence requirement) | Only if D14 keeps DRM **and** the user consents |
| `dl.google.com` | Widevine CRX fallback URL | Same |
| `www.google.com` (path `/dl/release2/chrome_component/` only) | Widevine CRX fallback URL | Same. The test should match on the path, not the whole host |
| `<eg crash host>` | Crash reports (F63) | Only when the user turns them on |
- **Must not appear:** `update.googleapis.com`, `*.helium.computer`, `services.helium.imput.net`, `*.mozilla.net`/`*.mozilla.com`, `clients*.google.com`, `safebrowsing.googleapis.com`.

## 6. Recommendation
- Keep D14 as **"DRM best effort, not in AC1"**.
- Ship the Widevine path disabled until consent, as Helium does, with the three Google CDN hosts allowlisted behind that consent.
- At P0, email `3pl@castlabs.com` for a VMP/3PL quote and terms for a company-owned Chromium browser. Budget it as **unknown; quote needed**.
- Until VMP is granted, document in the UI that Netflix and Prime may fail or play in SD.
- Self-host helium-services' `components` service with **our own** `COMPONENT_KEY` and `CUP_KEYS`. Patch `component_keys.h` (CUP key and pinned hashes) to our keys, so the browser never trusts Helium's server.

## 7. Open risks
- castLabs or Google may refuse 3PL access, or price it beyond budget. In that case DRM stays broken for premium streaming.
- The Widevine CRX on Google's CDN means some contact with Google once DRM is enabled. This conflicts with the "nothing to Google" goal unless it stays consent-gated.
- Google can rotate CDN hostnames. Re-check the netlog every Chromium major.
- The appcast XML is unsigned. A compromised CDN could hide updates (but not push bad ones). Consider short TTLs and HSTS on the update domain.
- The component-server keys and the Ed25519 update key become release-critical secrets. Write a rotation runbook.

## 8. Sources
- https://github.com/castlabs/electron-releases/wiki/EVS · https://developer.widevine.com/solutions/widevine-3pl · https://github.com/xbmc/inputstream.adaptive/wiki/Verified-Media-Path-%28VMP%29 · https://blog.samuelmaddock.com/posts/the-end-of-indie-web-browsers/
- https://primevideo.com/supported-browsers · https://medium.com/pallycon/why-cant-i-watch-netflix-in-ultra-hd-on-my-chrome-browser-525933dad5bb
- https://github.com/imputnet/helium-services (`svc/components/README.md`, `src/widevine.rs`, `src/google.rs`, `src/bergamot.rs`)
- helium-windows: `signing.py`, `scripts/installer.py` (`VMP_SIGNATURES`), `.github/workflows/build-steps.yml`, `patches/helium/windows/updater/*`
- Local clone: `patches/helium/core/component-updates.patch`, `patches/helium/core/translate/*.patch`, `chromium/components/helium_services/helium_services_helpers.{h,cc}`, `chromium/chrome/installer/helium_update_helper/payload_verifier.cc`
- Live `POST https://update.googleapis.com/service/update2/json` for app `oimompecagnajdejgnnjijobebaeigek` (win64), 2026-12-30
