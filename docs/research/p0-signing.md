# P0-8 · Code signing for EG Browser on Windows (D16)

Checked 2026-12-30. Read-only research. Prices are list prices in USD, before 18% GST, and need a fresh quote before purchase.

## 1. Findings

### 1.1 Microsoft Artifact Signing (formerly Trusted Signing): India does not qualify
- The quickstart prerequisites (updated 2026-11-20) say **Public Trust** certificates are only for organizations in the US, Canada, EU, UK, Australia, New Zealand, Japan, South Korea, Singapore, Switzerland, Norway and Israel. **Individual developers** must be in the US or Canada. **India is not on the list**, either for a company or for a person.
- **Private Trust** has no country limit, but it only works for App Control (WDAC) policies. It doesn't give public Authenticode trust, so it's no use for SmartScreen or for our updater.
- Other limits: it needs a paid Azure subscription, and validation takes 1–30 business days. You can't set a custom CN/O, and there is no EV.
- Pricing: Basic includes 5,000 signatures/month and Premium 100,000. The live pricing page now shows "$-" placeholders. The widely cited prices are $9.99/month and $99.99/month (unverified). Either way, it doesn't apply to us.
- Conclusion: **D16's worry is confirmed.** We can't use Artifact Signing unless we sign through a legal entity in one of the listed countries (for example a Singapore or UK subsidiary). That is a business decision for the owner.

### 1.2 Rules that apply to every option (2026)
- CA/B Forum ballot CSC-31: from 2026-03-01, a public code-signing certificate lasts at most **460 days**. DigiCert issues 459 days and SSL.com 458. In practice the certificate is re-issued about once a year.
- Since June 2023 the private key must live in FIPS 140-2 L2+ hardware or a cloud HSM. There are no more `.pfx` files.
- **SmartScreen:** since 2024 EV no longer gets instant reputation, so OV and EV behave the same. Reputation builds from download volume per file and publisher, and can dip when the certificate changes. Files installed without Mark-of-the-Web (Intune or GPO deploys, or our WinSparkle downloads) don't trigger SmartScreen at all. That matters if we distribute inside the company only.
- Always timestamp (RFC 3161) so signatures stay valid after the certificate expires.

### 1.3 Fallbacks: OV certificate with a cloud key
| Option | How CI signs | Cost per year (list) | Notes |
|---|---|---|---|
| **Azure Key Vault Premium + OV certificate** (SSL.com, DigiCert or GlobalSign) | Key is generated non-exportable in the AKV HSM (RSA 3072+). The CA issues a certificate for that CSR. CI signs with `AzureSignTool` or `dotnet sign code azure-key-vault` using a service-principal secret. Plain `signtool` can't reach AKV. | OV certificate: SSL.com about $65–129/yr (multi-year vs 1-yr), DigiCert about $400–700/yr. SSL.com charges a one-time **$500** AKV attestation fee. The AKV HSM key costs about $5/key/month for RSA 3072 (≈ $60/yr), plus cents for operations. | Unlimited signatures. AKV has a Central India region. The key and audit logs stay in our Azure tenant. |
| **SSL.com eSigner** (cloud HSM run by the CA) | `CodeSignTool` (Java CLI with TOTP secret), or **eSigner CKA**, which shows the certificate in the Windows store so normal `signtool /sha1` works. There is an official GitHub Action. | Certificate (≈ $65–129) **plus** a per-signing plan. Tier 1 is 240/yr for $180, Tier 2 is 1,200/yr for $765 (+$0.85 each over), Tier 4 is 12,000/yr for $2,250. | Simplest setup, but every signed PE file counts as one signing (see §1.4). |
| **DigiCert KeyLocker** | `smctl` plus the KSP for signtool | Was $65/month (≈ $996/yr) | **End of sale for new customers**, retiring in 2027. Its successor, Software Trust Manager, starts at $83/month (≈ $1,000/yr, 500 signatures). Too expensive and churning. Skip it. |
| **Certum Standard Code Signing in the Cloud** (SimplySign) | Virtual smart card through the SimplySign Desktop app with a TOTP login. Headless CI is fragile (a GUI session is needed, with community workarounds). | ≈ €209/yr (unconfirmed). EV in the cloud is from €379. | 5,000 signatures/month. Cheap, but a poor fit for unattended AWS builds. |

### 1.4 How many signatures we need
- Helium signs every `.exe`/`.dll` in the portable and payload trees, plus `setup.exe`, the update helper and 2 installers. After dedupe that is about 20 PE files per x64 release.
- Chromium stable plus security respins come out about every 1–2 weeks, so 40–50 releases a year, plus beta builds: **about 1,000–1,500 signatures a year**.
- That pushes eSigner to Tier 2–3 ($765–1,575/yr). Per-signature pricing loses to AKV here.

### 1.5 What Helium-Windows does today (our signing step must replace this)
- Sources: `signing.py` and `.github/workflows/{main,build-steps}.yml` in imputnet/helium-windows.
- `signtool sign /fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 /dlib Azure.CodeSigning.Dlib.dll /dmdf metadata.json` runs in batches of 32 files. Then `signtool verify /pa /all /tw`, where a warning also fails the build.
- The metadata uses `AZURE_SIGNING_ENDPOINT`, `AZURE_SIGNING_ACCOUNT` and `AZURE_SIGNING_CERTIFICATE_NAME`. The secrets are `AZURE_TENANT_ID`, `AZURE_CLIENT_ID` and `AZURE_CLIENT_SECRET`. `ExcludeCredentials` forces EnvironmentCredential only. This is **Artifact Signing**, which we can't get.
- The steps run in this order:
  1. stage the build
  2. Authenticode-sign the deduped binaries (descriptions "Helium" and "Helium Update Helper")
  3. **VMP-sign `chrome.exe` and `chrome.dll` with castLabs EVS** (only if `EVS_PASSWD` is set), which writes `chrome.exe.sig` and `chrome.dll.sig`
  4. snapshot the inventory
  5. build the NSIS and mini installers and the portable package
  6. check the packages against the snapshot
  7. sign the two installers
- **Hard coupling:** the update helper (`payload_verifier.cc`) requires `WinVerifyTrust` to succeed **and** either the signer's **O=** to equal the build arg `winsparkle_authenticode_org` (`WINSPARKLE_AUTHENTICODE_ORG`) **or** a valid Ed25519 signature. So the installer must carry a **publicly trusted** signature, and the O= must be our exact legal company name.
- **Our replacement (`browser/eg/scripts/sign.py`):**
  - keep the stage, dedupe, verify and snapshot logic
  - swap the `signtool … /dlib` call for `AzureSignTool sign -kvu <vault> -kvc <cert> -kvi/-kvs/-kvt -fd sha256 -tr <CA TSA> -td sha256`
  - keep `signtool verify /pa /all /tw`
  - put the AKV service-principal secrets in AWS Secrets Manager
  - set `/du` to our URL and `winsparkle_authenticode_org` to our legal name

## 2. Recommendation
**Azure Key Vault Premium (Central India, HSM key, non-exportable) with an SSL.com OV code-signing certificate, signed in CI with AzureSignTool.**
- Year 1: ≈ $129 (1-yr OV) + $500 (AKV attestation, one-time) + ≈ $60 (AKV key) = **≈ $690**. Later years: **≈ $190/yr**, or ≈ $125/yr on a multi-year OV order. Add 18% GST where it applies.
- Why this one: there's no per-signature fee (we need 1,000+ a year), it is headless-CI friendly, we own the key and the audit log, and it works from AWS with a service principal. The CA can be swapped later (DigiCert or GlobalSign also issue for AKV keys) without changing the pipeline.
- Runner-up: **SSL.com eSigner with CKA** (no Azure at all) at ≈ $129 + $765 = **≈ $900/yr**.
- If the owner sets up an entity in an eligible country, Artifact Signing (≈ $120/yr Basic) becomes the cheapest option and matches Helium's pipeline one-to-one.

## 3. Open risks
- **OV validation of an Indian company:** the CA checks MCA/ROC registration, a D-U-N-S number or legal-opinion letter, a phone number in a public directory, and a callback. Allow 1–2 weeks. The legal name becomes the **O=** in the certificate and in `winsparkle_authenticode_org`.
- **Re-issue every year (460-day rule):** keep the same O= so the update helper keeps passing. On key rotation, the Ed25519 path covers the gap. Write a runbook.
- **SmartScreen warnings on the first public downloads** until reputation builds. This doesn't affect internal deploys without MOTW.
- The prices above come from vendor pages and resellers in Dec 2026. The SSL.com AKV fee and AKV per-key price need confirming in the calculator or a quote.
- The AKV service-principal secret is now a crown-jewel secret. Scope it to the "Key Vault Crypto User" role on one key and rotate it every 90 days.

## 4. Sources
- https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart (prerequisites: country list)
- https://learn.microsoft.com/en-us/azure/artifact-signing/faq
- https://azure.microsoft.com/en-us/pricing/details/artifact-signing/
- https://cabforum.org/2025/11/17/ballot-csc-31-maximum-validity-reduction
- https://www.ssl.com/guide/esigner-pricing-for-code-signing/ · https://www.ssl.com/how-to/code-signing-with-azure-key-vault/ · https://www.ssl.com/guide/supported-cloud-hsms-document-signing-ev-code-signing/
- https://docs.digicert.com/en/digicert-keylocker/overview/licensing.html · https://www.digicert.com/content/dam/digicert/pdfs/digicert-keylocker-to-stm-comparison.pdf
- https://shop.certum.eu/standard-code-signing-in-the-cloud.html
- https://azure.microsoft.com/en-us/pricing/details/key-vault/ · https://www.geocerts.com/docs/code-signing/cloud-hsm/azure-key-vault/
- https://learn.microsoft.com/windows/apps/package-and-deploy/smartscreen-reputation · https://learn.microsoft.com/windows/apps/package-and-deploy/code-signing-options
- `gh api repos/imputnet/helium-windows/contents/signing.py`, `.github/workflows/build-steps.yml`, `main.yml`
- Local Helium clone: `chromium/chrome/installer/helium_update_helper/payload_verifier.cc`, `chromium/chrome/updater/winsparkle.gni`
