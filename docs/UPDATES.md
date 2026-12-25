# WePlay signed update patcher

Version, update sequence and channel of the current build are constants in
`tools/desktop/build_rc2.py`; published versions are listed in the
[changelog](../CHANGELOG.md). Which channel uses which manifests is described in
[release channels](RELEASE-CHANNELS.md). All three editions share one installer.
Protected copies require the isolated signed manifest. Adapter pins and builder
inputs: [adapter migration](launcher/INSTALL-AND-UPDATE.md#adapter-migration).

Two sequences have special cases. Sequence 30 (rc4.01) keeps its original signed
URL, because changing a signed URL at the same sequence invalidates the update on
clients that cached the earlier offer. Sequence 29 (rc4.00) was approved for one
exact installer; see the [rc4.00 gate](RC4-RELOAD-RELEASE-GATE.md).

The RC3.4 bootstrap and later launchers can check for signed preview releases at
startup and on demand. Checking does not hold the game operation lock or require
sign-in. It reads up to twenty releases from the fixed public repository
`R4nd0/Settlers-7-WePlay-Edition` and checks the newest eight releases containing
`weplay-update.json`. This intentionally includes prereleases: the existing
RC2/RC2.1 releases are prereleases and GitHub's `/releases/latest` would omit them.
Existing releases without signed metadata do not produce a false update notice.

When a signed release has a greater sequence than the installed launcher, the
launcher shows the version and release notes. Installing is a separate explicit
action. It downloads the complete `Setup.exe`; this initial patcher uses no ZIP
extraction, binary delta, remote command, arbitrary URL or extra runtime library.
The normal installer remains available for initial installation and recovery.
The home page displays a prominent update notice and install button; a footer
install link is visible across pages, including initial game preparation. The
Updates tab shows notes, a manual check and the previous failed-install status.
An unavailable feed produces a nonmodal notice without blocking game launch.

## Trust and local state

The shipped `update-key.json` pins an RSA-3072 public key. Release metadata is
canonical ASCII JSON signed with RSA PKCS#1 v1.5/SHA-256. The Python standard
library verifier checks the complete encoding and signature, fixed repository,
preview channel, version, monotonic sequence, tag, exact asset URL, size and
SHA-256. The Windows helper independently repeats signature and installer checks
with Windows cryptography before execution. Only the public verification key is
shipped. A hash in an unsigned GitHub asset is not accepted as authenticity.

HTTPS requests do not send tokens, cookies, account data, saves or configuration.
Redirects are bounded and allowed only to GitHub and GitHub's download storage
hosts. Downloads are bounded to 768 MiB and written into a new private staging
directory. Invalid, changed, cancelled or partial downloads never become an
executable update. `State/Updates/highest.json` remembers the highest verified
sequence and its payload digest, preventing a later old feed from downgrading
the offer. Cache commits use a separate short local lock so a startup check can
coexist with the main game UI. This does not prevent a provider/network attacker
from withholding updates; authenticity and replay resistance are not an uptime
guarantee.

The installed `desktop-release.json` includes `version`, `update_sequence` and
`update_channel`. The initial trusted bootstrap has sequence 1. Updates must
increase the sequence even when a displayed version is reused. Do not sign two
different payloads with the same sequence. Signing-key rotation needs a trusted
launcher migration; silently replacing the key breaks the existing trust chain.

### Version selection (switch back)

From the first release after rc4.18-dev.5 the Updates tab has an opt-in **Show version selection**. It
lists the signed releases of the selected channel (`update-versions`: up to 12
manifests from the newest 50 GitHub releases; Stable lists only non-prerelease
releases). Each entry is a verified signed manifest; the envelopes are cached in
`State/Updates/versions.json` (`versions-stable.json`) so the install uses
exactly what was shown and re-verifies it.

`update-install` with `{"sequence":N,"selected":true}` installs that release,
older ones included. It is refused for the installed sequence (`update_current`)
and above the verified high-water mark (`update_downgrade`). The handoff record
carries `"selected":true`; the native helper accepts a lower sequence only with
that flag and still checks signature, Setup hash, channel and isolation. Without
the flag an older manifest stays a refused downgrade. Listing can raise the
high-water mark but never lowers it, so after switching back the newer releases
are offered again. Releases older than this feature reinstall their own
launcher, which offers the newest release again.

## Safe handoff and recovery boundary

The backend checks the actual parent launcher PID, executable path and Windows
creation token, then downloads and verifies the installer. RC3.5 copies a verified
native `WePlay.UpdateHelper.exe`, public pin and signed manifest under
`State/Updates/<random-id>`. The helper embeds its public verification key and
does not depend on the application's Python/.NET runtime files, so the old runtime
is not held open during replacement. The final installer hash check and launch
retain a non-writable file handle. RC3.4 used a PowerShell helper; the new package
contains no scripts and requires no change to Windows execution policy.
The helper opens and verifies exact launcher/backend process handles, takes the
same per-app update mutex checked by the launcher, and acknowledges readiness
before the old UI exits. Reused PIDs, changed helper files and unexpected paths
are rejected. It then waits for both old processes to exit, refuses running S7
games or local S7 services, and checks the installer hash again. A reopened
launcher is blocked while the helper holds the mutex. The verified installer
runs with a fixed silent argument list targeting the same app folder; after
success the helper releases its mutex and starts the new launcher.

Preferences, Discord grants and saved games are not update payloads. Setup's
source contains no `State`, `Instances` or `LocalData`; those local directories
remain in place. A changed copied-game contract uses the existing staged
installation transaction: create and verify a separate game instance, copy
supported preferences/saves and atomically switch `installation.json` only
after verification. Starting with RC3.7.1, the previous instance
remains available until that commit, then its unchanged owned game files are
automatically retired. Personal, unknown and modified files are retained.
Busy or unsafe old copies remain referenced for a later Help cleanup; their
cleanup failure does not undo the successfully prepared new version. The chosen
storage container is reused, and choosing an existing owned copy resolves to
its container rather than nesting copies. The safe staged switch still needs
temporary space for one additional full copy. GUI-only changes do not demand
another full game copy. Startup can also retire a backlog after verifying a
current active copy, without preparing another game copy. Busy, corrupted or
unmatched active copies defer this cleanup. Published RC3.7 still needs the
manual cleanup action.

Recovery is deliberately limited: a failed Setup relies on Inno Setup's normal
installation transaction; a failed new game preparation retains the active old
instance. There is no automatic post-update health rollback, simulation test or
delta-patch rollback. If the installer itself fails, the helper records a fixed
error under `State/Updates/status.json`; the downloaded verified Setup and prior
game instance remain available for repair if preparation did not commit. Unknown files and personal data are
never deleted to make an update succeed. An obsolete or unsigned launcher needs
the bootstrap installer once before it can recognize signed future updates.
If an existing RC3.4 handoff is blocked by its current script policy, run the
RC3.5 installer directly once rather than changing that policy. See
[Windows helpers](launcher/LAUNCHER.md#windows-helpers).

The [2026-11-03 update/patch audit](launcher/INSTALL-AND-UPDATE.md#why-updates-failed-in-the-past) records reproduced
package-overlay and portable-metadata failure cases, incomplete-copy cleanup
limits and disk-budget concerns in the audited revision. The
[recovery changes](UPDATE-RECOVERY.md) implement the remedies without changing
the published installer or relaxing its verification.

## Maintainer: signing and publishing

The signing key was generated locally at `work/updates/signing-key.dpapi`. It is
an encrypted CurrentUser DPAPI blob, not a plaintext private key. Its encryption
depends on this Windows user's DPAPI profile; preserve an appropriate secure
signing-machine/profile backup. Never commit the blob, export a raw key into
logs or ship a private key. The public pin is
`tools/installer/update-key.json`. `sign_manifest.ps1` refuses to overwrite an
existing key/pin pair. No user-facing updater can mint release signatures.

After building and testing a future installer, use a new sequence and tag:

```powershell
python -B tools/updates/build_release.py --setup outputs/Your-Verified-Release/Setup.exe --output outputs/Your-Verified-Release/weplay-update.json --version 2.0.0-rc3.10 --sequence 9 --tag v2.0.0-rc3.10 --notes-file work/updates/release-notes.txt
```

The tool validates the metadata, signs inside Windows cryptography, verifies the
finished envelope against the shipped pin and writes a new manifest. It does
not upload anything. Its result prints a reviewable `gh release create` argument
list including both assets and the fixed repository. Publish only the reviewed,
verified installer and its matching signed manifest to that exact tag. Example:

```powershell
gh release create v2.0.0-rc3.10 outputs/Your-Verified-Release/Setup.exe outputs/Your-Verified-Release/weplay-update.json --repo R4nd0/Settlers-7-WePlay-Edition --prerelease --title "WePlay 2.0.0-rc3.10"
```

Publishing is an operator action; the implementation does not silently create
or overwrite a release. Existing published assets remain intact.
The release ZIP includes the separately downloadable Setup
and signed manifest; the updater continues to validate and download Setup.
Building/signing a local candidate does not publish it
or update a user's PC; publication remains a separate operator action.
Maintainer signing tools may use PowerShell/CNG locally; they are not shipped
and do not add a PowerShell prerequisite to RC3.5 player operations.

## Validation

The updater tests use an independent temporary CNG/DPAPI fixture key, invented
installer bytes, isolated app/state/save directories and mocked HTTPS responses.
They cover canonical/signature validation, foreign hosts and payloads, unsigned
prereleases, replay, overlapping cache commits, tampered/cancelled downloads and
Windows process identity. Windows PowerShell's validation mode rechecks a valid
signature/hash and rejects tampering while never executing an installer. A
production-mode waiting fixture verifies real process handles and the exact
named mutex, then stops the helper before any invented installer can run.
These tests do not alter a real app, saved game, registry or published release.

Five additional opt-in Windows lifecycle fixtures build harmless temporary
launcher, backend and installer executables using the local .NET SDK. They
exercise readiness, the real named mutex and exact process-exit wait, successful
installation/restart, installer failure without restart, incorrect process
creation tokens, concurrent helpers and installer tampering after readiness.
They use a disposable signing key and isolated paths containing spaces. All five
pass.
