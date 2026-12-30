# Native Store integration

This branch provides a combined ELF with the native PlayStation Store interface,
local admin panel, NAS catalog and PKG Manager install queue. Revision 33 has
been tested on PS5 firmware 13.60. The console owner confirmed that its progress
flicker fix works. The build record is in `../docs/store-build-r33.json`.

The Store supports distinct Original and Flexible layouts, V2 publishing,
cached artwork, PS4/PS5 badges, in-place carousel and All sorting, and a
single-page installer. Package checkboxes, edition switching, controller
scrolling, installed-package states and live progress use the existing grouped
install queue. Ordinary PKG Manager builds retain the original interface and
title grouping. The combined build requires no companion PC server.

## Implemented

- Embedded `/admin/` frontend and native authenticated API. Admin catalog
  metadata, access groups, v1 layouts, v2 drafts and v2 publications persist under
  `/data/pkgmgr/store/admin.sqlite`. Revision checks prevent stale saves; both
  layout versions retain rollback history. Both editors have native previews.
- Admin transfer listings use the real queue. Stalled cancellation rechecks the
  job and rejects PS5-owned installs; history clearing affects only selected,
  eligible terminal jobs.
- Authenticated scanner snapshots, stable package identities, and opaque icon
  routes. A title's update/DLC products inherit its base artwork when available.
- Native queue endpoints and an opt-in Store broker transport. Queue admission
  is distinct from AppInstUtil acceptance. Lost responses reconcile by package
  identity; failed submissions allow retry. Store requests reuse the existing
  queue and installer, including pending/submitted duplicate protection.
- Bundle admission accepts selected base/update/DLC packages for one exact title
  ID, validates all selections, and queues them atomically in that order. An
  already queued base can satisfy the existing missing-base dependency rule.
  This does not bypass other installer eligibility checks.
- Imported Store fixes for 13.60 layout caching, `media.uri` artwork, foreground
  detection, and install rejection/Retry remain in the client sources.

## Grouping rules

The catalog keeps base games, updates, and DLC together by source and exact title
ID. Missing IDs/sources stay separate. Existing browser card groups remain
untouched: visually grouping different title IDs does not make their DLC
interchangeable. Stable package IDs derive from scanner paths; moves create new
identities. Requests resolve current scanner data before enqueueing, and the
scheduler performs its normal checks again before installing.

The native installer shows base, update and DLC selections on one page, with
the game's artwork beside the list. Checkboxes feed one grouped install action.
Installed packages are disabled. PS4/PS5 edition switching and progress updates
happen in place. Circle returns to the entry surface without cycling through
selection changes. Failures retain a reason and allow retry when appropriate.

## Authentication

New installations open admin without a password. Admin Overview provides
Enable password, Change password and Disable password controls. Enabled
passwords require at least four Unicode characters (maximum 1,024 UTF-8 bytes)
and use libsodium's existing password hashing API. The empty credential value
represents explicit password-free mode; the database remains owner-only.
Existing password hashes are preserved on upgrade. Older generated bootstrap
passwords remain in `/data/pkgmgr/store/initial-admin-password` until changed
or disabled, and the login screen explains where to find them. A password
change clears old sessions and gives the changing browser a new session.
Sessions expire after eight hours and are invalidated on daemon restart.
Password-free mode and enabled protection both persist across restarts.

A separate owner-only `native-token` file rotates on daemon startup. Queue APIs
require this credential and a loopback connection. Admin sessions cannot submit
Store queue requests. Source snapshots require admin or local native auth.
HTTP has no transport encryption; use admin access only on a trusted local
network. No credentials are included in the repository or logged.

## Combined test build

`make` builds ordinary PKG Manager. `make STORE_UI=1` includes the admin assets,
API, persistence, icons and queue bridge. It requires target Jansson and
libsodium; set `STORE_DEPS_PREFIX` if these are outside the SDK target prefix.
Node/npm are build tools, not PS5 runtime dependencies or a companion server.

The `--pkgmgr` Windows Store build profile (or `NATIVE_STORE_PKGMGR=1` in the
shell builder) selects the local queue transport and session. It uses only
`http://127.0.0.1:8844`, authenticates with the local native token, and retains
the existing native foreground/press confirmation. Its session directory is
`/data/pkgmgr/store/runtime` (`/user/data/...` from ShellUI), separate from the
standalone Store's PC-server configuration.

PKG Manager starts its HTTP API first, then sends the embedded Store launcher to
local elfldr on port 9021 after at least one package is indexed. If the catalog
is initially empty, source configuration and scanning remain available in the
original UI, and launch is deferred until the catalog is populated. A failed
launcher delivery is not automatically retried. A single distributed ELF embeds
the Store launcher, ShellUI component, resident broker, and existing installer
helper; they still run as separate processes where required.

Build the Store with `build-store-windows.py --pkgmgr --diagnostics` and its
existing SDK/LLVM/CMake/Ninja/Node/OnionHEN arguments. Prepare the pinned SMB source
with `python tools/prepare_libsmb2.py build/libsmb2-src`, then build its `smb2`
CMake target using the generated `windows-ps5.cmake` toolchain, Ninja, static
libraries, and GSSAPI/KRB5 disabled. Build both web frontends. Finally run:

```
python tools/build_combined_store_windows.py --sdk <SDK> --llvm <LLVM18/bin> --smb-library <built-libsmb2.a> --node <node.exe>
```

The output and SHA-256 manifest are in `build/combined-store/`. The Makefile
also accepts `STORE_UI=1 STORE_COMBINED=1 STORE_RUNTIME_ELF=<local-profile-ELF>`
with the normal PS5 toolchain. Build tools run on the development PC; the
distributed program requires no companion PC server.

V2 draft storage, publication and switching between Original and Flexible are
implemented. The revision notes below describe the development sequence and
include test requests that have since been completed. The current status is
summarized above. Firmware 14.00 has not been validated for this combined build.

The first combined ELF was deployed on 13.60: HTTP routing and the ShellUI hook
started, but the resident session was cleared by an unsupported saved-list poll,
and the full catalog exceeded the visual snapshot limit. Revision 2 handles
unsupported native utility APIs separately from admin authentication and removes
redundant product names when compacting the projection. All 172 captured packages
pass the native parser and Store adapter on the host. Revision 2 has built but
still needs console verification. The installer helper's startup timeout is a
separate unresolved issue. Do not distribute
it as a verified release. The combined build's native visual snapshot limit is
1 MiB; oversized catalogs fail explicitly rather than silently dropping
packages. Advanced queue/history and wishlist utility views are not yet fully
adapted to the local backend; PS5 Downloads remains the install status UI.
The local queue utility poll uses `/api/store/installs`; this and `/api/store/saved`
currently return authenticated 501 responses without revoking the native session.
Submission and per-package queue status use the existing `/api/store/queue` API.
`/data/pkgmgr/store/projection-status.txt` records the last changed projection
result, product count, original/compacted byte sizes, and compaction pass. It
contains no tokens or catalog contents. The size limit is 1048576 bytes in revision 5.

Revision 2 console testing confirmed catalog population, but switching tabs left
blank tiles. `image_arm_eval=5` and `image_capture_immediate=0` identified the
image adapter's rejected artwork list: it recognized only companion-server
routes. Revision 3 adds the exact PKG Manager icon and placeholder routes to
that adapter, retaining the configured-origin and projected-URL checks. The
existing recycled-tile `media.uri` recovery remains intact. Host regression tests
cover arming, different product IDs on reused tiles, return navigation, placeholder
art, and delegation of unlisted or wrong-origin URLs. Console verification is pending.

Revision 3 console diagnostics confirmed image-adapter activation and catalog
delivery. Five remaining missing covers returned HTTP 404: the manifest held
old NAS paths for packages moved into another folder. The cache fallback also
required NAS access to recompute its key, making existing local artwork unusable.
Revision 4 refreshes the manifest through the existing incremental scanner before
launching Store, and reads cached icons first using validated saved metadata.
That artwork lookup makes no NAS calls, rejects mismatched or ambiguous cache
entries, and does not change install eligibility or queue behavior. Failed SMB
scans retain cached catalog entries. Startup can take longer while refreshing;
wait for Catalog ready before opening Store. New failures log the opaque artwork
ID without NAS paths. Revision 4 still requires console testing.

Revision 4's console scan completed in two seconds and found 183 packages; Store
then failed because the expanded projection exceeded 128 KiB. Revision 5 raises
the shared combined-profile projection budget to 1 MiB and its stage-count limit
to 8192 while preserving the 900-byte per-evaluation bound and the native 2 MiB
envelope transport. The standalone imported profile keeps its old limits.
Host tests cover 183 and 1000 products, native parsing, staging/reconstruction,
Store adapter/layout activation, and acceptance/rejection at the byte boundary.
The startup rescan is intentionally retained, as is Admin Overview's Rescan
control; background scanning was deferred after measuring the two-second scan.
Revision 5 was confirmed on 13.60: startup, navigation and artwork work, apart
from the separately identified Valhalla DLC title-ID/artwork association.

Revision 6 addresses the reported jump to the top at each additional grid batch.
The local projection already contains every product, but CatalogServerDataSource
was returning only the requested slice (typically 30). For the active local
fallback only, the initial zero-offset request now returns the complete bounded
category (up to 1,000 products) with matching count/limit metadata. This avoids
subsequent list-growth transitions while scrolling; it does not attempt to set
native focus coordinates or remount the grid. Ordinary layouts, remote categories,
and explicit nonzero-offset requests retain their previous behavior. Artwork,
startup scanning, install queue and grouping are unchanged.

Host tests cover complete initial lists at 36, 183 and 1,000 products, repeat-entry
ordering, later slices, delegation, incomplete-data rejection and uninstall.
Compact catalog status adds `completeCategoryCalls` and `completeCategoryProducts`.
Native focus/scroll behavior still needs console verification; these tests exercise
the real adapter/overlay contract, not the proprietary grid renderer.

For the first test, reboot and jailbreak 13.60 using the usual process, keep
Store closed, and have elfldr listening on 9021. Load only the combined ELF.
Use port 8844 for the original PKG Manager UI and `/admin/` for administration.
Wait for Hook armed and Catalog ready, then open Store. Check Browse Packages
for one title, install its base, add an update/DLC, and confirm acceptance or
rejection/retry in Downloads. Keep the PC companion server stopped to verify
that all catalog/art/install requests use the console and NAS directly.

## Validation

Native host tests cover SQLite restart/CAS/rollback/history, API authentication,
layout validation, title bundles, queue duplicate protection, actual native
acceptance versus admission, and rejection/retry. Broker tests cover lost-response
reconciliation without duplicate submission. The existing scheduler tests run
against its real worker with mocked platform installation calls.

Windows tests use test-only POSIX adapters and actual SQLite, Jansson, and
libsodium. They do not establish PS5 filesystem-permission or fsync behavior.
The C-produced projection also passes the real JavaScript adapter and local
layout fallback. Tests cover a 36-package title across pagination, return
navigation, shared artwork, and isolation from another same-named title.
Native API regression tests also generate 172 packages and distinguish optional
API absence from actual authentication failure. `STORE_SCANNER_FIXTURE` optionally
uses a local scanner JSON capture; `STORE_LARGE_PROJECTION` writes its projection
for the resident codec and JavaScript tests. Do not commit private scanner captures.
PS5-target builds complement host tests but do not replace console tests. Linux host tests can be run with `sh tools/test_store_native.sh`
with a C/C++ compiler, Node, pkg-config, and Jansson/libsodium development libraries.

Additional regression commands:

```
node --test store/tests/*.test.cjs
node --test frontend/tests/*.test.mjs tests/test_segment_sender.mjs
python3 tests/test_store_admin_assets.py
cd store/backend/admin-app
npm ci
npm run build
```

## Revision 7 install recovery

Revision 6 console logs showed the installer ELF was delivered, but never
connected to its IPC listener within 25 seconds and created no entry log. This
predates native install submission. The helper had a mandatory import of
`sceAppInstUtilAppInstallAll`, an optional shortcut API absent from the previous
working HTTP installer's imports. Revision 7 resolves that API only when a
shortcut operation needs it, and checks the built helper has no such mandatory
import. The entry log now precedes signal setup. This is a startup fix candidate;
console testing must confirm the missing callback's cause and resolution.

The native queue reports `submissionFailed` only after a successful enqueue
receipt identifies the current job, the queue confirms a retryable terminal
failure, and no native acceptance has ever been observed for that job. The
resident decoder validates that optional flag, and the status model requires the
exact active product and valid session baseline before releasing reconciliation.
A new explicit Retry can then proceed. Missing receipts, unknown outcomes,
mismatched jobs/products and post-acceptance failures retain their prior gates.
No automatic resubmission was added. Revision 6 navigation behavior is unchanged.

Host regressions: `tests/test_store_queue_broker.cpp` exercises queue receipt and
native-acceptance history; `tests/test_store_submission_failure.cpp` exercises the
production resident decoder and status model with bridge/foreground test doubles.
The latter links `store_resident_client.cpp`, `store_install_status_model.cpp`, and
OnionHEN's `third_party/cjson/cJSON.cpp` (with that directory on the include path).
Both pass on Windows LLVM 18. PS5-target build and embedded-helper checks pass;
revision 7 console testing confirmed Retry recovery, but the helper still failed
to connect and left no main-entry log on either attempt.

## Revision 8 helper startup trace

The R7 helper was delivered twice (83,248 bytes each time); both callback waits
expired at 25 seconds with no main-entry log. Removing the optional shortcut
import was insufficient. The remaining installer-only imports included
`getppid` (diagnostic-only) and `_exit`. R8 removes `getppid` and uses standard
libc `exit`, also used by the SDK's own process-termination path. Their actual
availability on the console has not yet been established.

A small ELF entry shim now emits `/data/pkgmgr/helper-boot.txt` and stdout markers
before the SDK runtime initializes. It resolves only file I/O through the
loader-provided symbol resolver, records whether the removed exports exist, and
then restores the original stack/argument and enters the unchanged SDK `_start`.
The tracer has no undefined imports, allocator or mutable global state. It does
not change runtime initialization or firmware support. Source reference for the
loader contract and startup order: [SDK CRT](https://github.com/ps5-payload-dev/sdk/blob/master/crt/crt.c).
A direct main-entry stdout marker precedes filesystem/service setup.

The parent now reports loader output EOF/read errors with elapsed time and byte
counts, retries interrupted ELF sends, and returns ETIMEDOUT for a callback
expiry instead of a stale Broken pipe errno. Tests cover the real pre-runtime
tracer with primary/fallback resolver handles, absent exports, failed file opens
and null loader arguments. The built entry shim and embedded artifact were
checked. The Store child is byte-identical to R7, preserving navigation and Retry.
R8 has not been console-tested; the missing callback's exact cause remains open
until the pre-runtime markers can be captured.

## Revision 9: verified helper startup and layout notification

R8 was tested twice and timed out before IPC. Its missing pre-runtime marker
was a false negative: an independent minimal ELF reached main but the old
loader-symbol callback could not resolve its file functions. R9 uses the SDK's
existing syscall bootstrap for the marker, checks carry-flag errors, then enters
the original SDK entry. The corrected marker was independently captured on
13.60 before testing the actual helper.

The helper reached ELF entry but stopped before main while loading
`libSceAppInstUtil.sprx`. Independent dlopen and normal module-loader probes also
stopped at that load. AppInstUtil is now loaded explicitly after network/user
initialization, IPC connection and watchdog creation. Required exports are
checked before initialization; the helper has no eager AppInstUtil dependency.
No package request is accepted before a successful READY response.

A startup-only console probe exercised the real `install_process_start` loopback
upload, embedded R9 helper and IPC protocol. It received READY with result zero,
then closed IPC without submitting an install. The helper log confirms all four
exports resolved, initialization returned zero and cleanup exited normally.
Thus receiving/spawning the ELF works; moving module loading later fixes the
reproduced startup failure. A full Store install still needs an R9 test after a
clean reboot (earlier failed probes may remain alive).

The new screenshot's layout warning appeared over a populated game page, and
the later report showed `full_install_eval=1`. The startup warning timer could
survive success and fire during a later RunScript reset. It now resets on success
and cannot warn after the initial layout has succeeded. Navigation, Retry, NAS
and title grouping behavior are preserved.

Validation: native Store and combined ELF builds passed, all 12 Store JavaScript
tests passed, boot-marker error-path tests passed, embedded child hashes/counts
were verified, and the SMB library is unchanged. Linux protocol tests could not
be rerun because Docker's Windows named pipe remains inaccessible to this
session. Live startup diagnostics are in `build/store-tests/r9-*.txt`;
`build/combined-store/manifest-r9.json` identifies the 13.60 test ELF. The combined
ELF has not yet been deployed; only independent startup probes were run.

SDK startup references: [syscall bootstrap](https://github.com/ps5-payload-dev/sdk/blob/master/crt/syscall.c)
and [module loading](https://github.com/ps5-payload-dev/sdk/blob/master/crt/rtld_sprx.c).

## Revision 10: native output sizes and download survival

R9 successfully admitted both Lies of P and the known-good Terminator 2D. Each
returned one transferring status, then the helper vanished. The parent treated
loss of monitoring as install failure and stopped the raw HTTP server while
Downloads was reading package ranges. This explains the subsequent connection
error without establishing a bad package or NAS failure.

Comparison with the working Store installer's native ABI revealed three
truncated structures in PKG Manager: metadata was 0x30 instead of 0x70, PlayGo
output was 0x2700 instead of 0x2708, and status was 0x258 instead of 0x2c8. A full
native status write could overwrite 112 adjacent bytes. R10 restores the
reserved fields and patch version, fixes remain_time to float, asserts sizes
and offsets, and queries into an isolated 4KiB scratch buffer. IPC is now version
3 so both ends agree on the larger response. Compact logs bracket the first
three status calls and every thirtieth call, plus failures.

After successful admission, a failed/unavailable status query now disables
monitoring without clearing the busy job, stopping its stream, or resubmitting.
Empty/none status with no native error also remains unconfirmed. Native reported
errors still follow normal failure handling. While monitoring is unavailable,
byte counters, installed-title presence, and the finalization timer cannot
declare completion or close the source URL. Check PS5 Downloads and explicitly
cancel the retained transfer after completion; this conservative fallback also
keeps later queue jobs from replacing the live stream. Explicit cancellation,
shutdown, and a confirmed source-read failure retain their cleanup behavior.

Validation: the Windows host regression writes native status data by independent
byte offsets, including a 4KiB extended write, through the real query adapter.
One hundred polls preserve wire-header/adjacent canaries and decode the correct
error/copy fields; failed queries expose no partial status. Combined PS5 build
and artifact checks pass. Native Store and SMB hashes remain identical to R9.
The full Linux process suite was not rerun (Docker named-pipe access unavailable).
R10 was subsequently tested on a freshly booted 13.60 console: Terminator 2D:
NO FATE transferred all 670,983,432 package bytes, progressed through promoting
to playable, and completed in the queue. The helper replied to orderly
termination before the stream stopped. Both screenshots confirm admission and
Installed. Evidence: `build/store-tests/install-r10-live.txt` and
`build/store-tests/screens-r10-install/`. This validates the normal install path;
the monitoring-loss preservation fallback was not triggered by this test.

## Revision 11: private cards and quiet notifications

Player-facing cards and account messages no longer display the Console ID.
Internal account matching remains intact. Routine on-screen diagnostics default
to off. One startup notification reports that Store is ready and the package
count; errors and prompts requiring action remain visible. Admin Overview has
Console notifications > Debug Mode to restore routine startup/install notices.
This setting applies to subsequent notifications immediately, persists on the
PS5, and does not change file-based diagnostic capture or native Downloads UI.

The authenticated `/api/admin/settings` endpoint accepts only a boolean
`debugMode`; an atomically replaced private `debug-mode` file in the Store state
directory is shared with the launcher and ShellUI. Missing settings mean quiet.
Tests cover authorization, strict typing, default state, persistence and disabling.
All 13 Store tests pass, including real rendered cards in all account states
without a Console ID. Admin TypeScript/Vite, Store and combined ELF builds pass.
Revision 11 was deployed and checked on 13.60. Startup diagnostics report 183
packages and one change; Lies of P (PPSA10621) now resolves under `[[ VERIFIED ]]`,
with artwork and installed version v1.12. The projection contains all 183
products, overlay/install scripts evaluated, and helper control is ready.
The user checked game cards and admin. Live Debug Mode toggling and layout
publishing were not exercised. Evidence: `build/store-tests/r11-log.txt` and
`build/store-tests/r11-packages.txt`.

## Revision 12: flexible layouts and navigation

Native V2 draft read/save/preview, active publication, history, and rollback now
run inside the ELF. Drafts seed from current V1 curation. Validation checks
shape, IDs, visibility, product references, limits and placement settings;
publication checks the complete transport size before changing active state.
Draft/active revision checks reject stale edits. The active renderer selection
is written in the same SQLite transaction as the publication or rollback.
Publishing an original V1 layout switches back without deleting the V2 draft.
Removed catalog references are reconciled for delivery; saved curation remains
recoverable. The admin reports missing references so they can be repaired.

The client enables the flexible scene renderer and can initialize V2 without a
cached native Store scene. The editor exposes Publish flexible layout directly.
The separate legacy V2-to-V1 stock-slot compiler is not ported; native builds
use direct V2 publication, while the original V1 editor remains available.

Startup/manual scans retain their existing dot-entry pruning and now reject
explicit hidden roots and cached paths containing hidden components. Ordinary
dots inside names and NAS hostnames remain valid. PKG Manager's header links to
`/admin/`, and Drives/Back to Drives goes directly to the drive list instead of
browser history. Source settings remain in PKG Manager's settings/SMB pages.

Validation: native API tests cover separate drafts/publications, stale revisions,
authentication, malformed input, seven custom tabs, non-default grid sizing,
rollback, restart persistence, switching to V1 and moved product references.
The native C projection passes the real JS adapter and flexible renderer with
1,000 products and no cached scene. All 14 Store tests, 18 frontend navigation/
grouping tests, hidden-path tests, TypeScript and both web builds pass. Store
and combined ELF builds pass. Native console rendering and UI interactions
still need the revision 12 console test.

## R12 console finding: V2 transport selection

Publishing V2 revision 1 on 13.60 caused Store to show Cannot load. Diagnostics
in `build/store-tests/r12-v2-failure/` show server projection status 200 with 183
products and 150,304 bytes, but ShellUI receives resident service_error (5),
projection_valid=0 and no visual stages. The combined helper's constructor still
selected layout version 1 despite the enabled V2 renderer. HttpBackend correctly
rejects a V2 reply when its caller advertises only V1; a reboot cannot fix this.

Source now shares `resident::pkgmgr_layout_version = 2` with a transport test.
The real codec/HttpBackend test reproduces rejection with the old constructor,
accepts the published layout with the corrected configuration, and checks V1
fallback and PKG Manager queue mode. It passed on Windows using the captured
layout and synthetic catalog; no console settings/publications were changed.
Revision 13 includes the corrected helper. A subsequent complete renderer check
also exposed missing V2 validation constants in the client script; these are
restored and the real adapter/renderer test passes again.

## Revision 13: V2 transport and optional admin passwords

The combined helper advertises V2 capability while retaining PKG Manager queue
routing. The transport regression exercises the actual HttpBackend and codec,
reproduces the previous V1-only rejection, accepts the V2 publication, and checks
V1 fallback. Its configuration constant is shared with the resident helper.

New admin databases default to no password. Existing hashes are preserved.
Overview controls enable, change or disable passwords; enabled passwords have
a four-character minimum. The browser opens directly in password-free mode,
hides Sign out when no login is needed, and retains its session after changing
a password. Password changes invalidate older sessions. The separate native
Store credential and loopback-only queue requirements are unchanged.

Validation: native API tests cover the open default, rejected short passwords,
setting a four-character password, changing it, old-session invalidation,
disabling, restart persistence, re-enabling and native-token isolation. V1/V2
publication and install admission/retry tests still pass. The real resident
codec stages a 1,000-product V2 projection; all 15 compiled Store JS tests pass, including
custom tabs and seeded shelves/banners without a cached native scene.
Admin TypeScript/Vite, Store and combined ELF builds pass. The embedded admin
assets and nested ELFs are verified. Installer and SMB library hashes are
unchanged from R12. Revision 13 awaits console testing.

## R13 console validation and layout follow-up

13.60 receives the active V2 publication: 183 valid products, resident fetch/load
result 0, valid lease, 294 staged chunks. Screenshot
`build/store-tests/r13-live/latest.png` shows the first shelf rendered. The admin
auth status is passwordRequired=true and initialPassword=false, consistent with
a configured password; disabling/re-enabling was not independently observed.
No install was tested in this capture.

The screenshot exposes a layout-quality issue. Published V2 revision 1 starts
with full-width, standard-height, four-column shelves; even Featured game was
seeded as a shelf. The renderer uses a full 820px view for one shelf row, caps
art height at 190px despite roughly 382px card width, and anchors Browse at the
bottom. Cover-only package art is therefore put into a wide image slot and
large gaps remain. This is the seeded layout/renderer geometry, not a catalog
transport failure. Next layout work should preserve artwork aspect ratios,
size shelf views to their contents, seed appropriate featured/banner sections,
and make the admin preview reflect the console geometry. The user's published
layout has not been modified. Evidence and saved layout are under
`build/store-tests/r13-live/`.

## Provenance

Native Store baseline: `CorruptName/ps5-native-kfc-store`, commit
`241e7133c9bf5de33cb574e9c7ca3b50e4f833ab` (PR #6). Client and projection/layout
sources retain their original notices. The imported client manifest describes
that historical build, not this integration.

Admin `App.tsx`, `api.ts`, and `Transfers.tsx` also preserve the local development
tree's transfer controls. See `source-provenance.json` for import hashes and
origins. Subsequent integration edits are tracked here. No SDK, game, credentials,
or built ELF was imported. Original imported README instructions describe the
standalone application; this document describes the integration's actual status.

## Revision 14: proportional artwork and shared layout preview

The native V2 renderer now contains artwork within its allocated rectangle,
using media dimensions when supplied and square package-icon proportions as
fallback. Shelf heights follow their content instead of reserving 820 pixels;
full-width default shelves use six columns. Featured sections use hero/banner
compositions with a separate image, headline and action buttons.

The admin SVG preview and native scene generator share
`shared/native-layout-geometry.mjs`. Run `node tools/sync_store_geometry.cjs`
after changing it; both build paths reject a stale generated copy. Preview
positions, row packing, image proportions and spacing follow the console;
platform fonts, focus effects and Store chrome are not simulated. The password
settings card now uses the same padding as the other admin panels.

A one-time persisted migration upgrades only documents exactly matching the
previous unedited defaults. Edited layouts and a selected V1 publication are
preserved. Revision history remains available and later restores are respected.

Validation: 17 tests against compiled Store scripts, native API regression with
three migration cases, V2/V1 transport and 1000-product codec/staging pass.
TypeScript, Vite and combined native builds pass. Packaged frontends and nested
ELFs verified; install helper and SMB library hashes match R13. The R14 artifact
is `build/combined-store/pkgmgr-store-13.60-r14.elf`; console appearance remains
to be verified on 13.60.

## Revision 15: select the active preview and restore panel gaps

R14 console screenshots confirmed proportional icons and compact shelves, but
opening Native Store administration still selected the original V1 editor while
the console ran V2. The editor now selects the active renderer on entry. Flexible
layouts expose separate published and draft previews; the published preview uses
the active API response and is the default when V2 is active. Opening the original
editor is an explicit action. No layouts are published by changing editor views.

The flexible preview includes the measured 256-pixel content inset and 64-pixel
inter-row gap from the 13.60 screenshots, a 16:9 viewport, and native-sized pill
buttons. Campaign actions use “Browse all” to avoid clipping. Native button boxes
now reserve the observed 72-pixel height. Platform backgrounds, font rasterization
and focus animations remain approximations. Password and notification panels
are grouped with consistent outer margins and gaps as well as inner padding.

Validation: TypeScript/Vite and native builds; 17 compiled-script tests pass.
R14's five screenshots and live admin were inspected. Local browser access to the
new preview timed out, so visual validation of the new build remains pending.

## Revision 16: publish an unchanged original layout from Flexible

The original editor previously enabled Publish only after a content change.
When the saved original layout already matched the defaults, this blocked the
switch back from an active flexible layout. Publication now also becomes eligible
when V2 is active, while retaining validation, busy-state and revision-conflict
guards. “Load original defaults” prepares a draft; “Publish original layout”
activates V1. An inactive original preview is labeled accordingly.

TypeScript/Vite and the combined build pass. The unchanged native API regression
was rerun, including V2-to-V1 publication and persisted renderer selection. Native
Store, install helper and SMB library remain unchanged from R15. Console test of
the corrected UI remains pending.

## Revision 17: Original preset through the flexible renderer

The native admin now opens a layout manager with Original preset and Flexible
editor views. Original previews the default V2 tabs, featured sections and shelves
using the same preview component as Flexible. Publish Original preset selects
that preset; Use saved flexible layout selects the existing flexible publication.
Viewing either option does not activate it. Existing selections are left unchanged
on upgrade; a legacy V1 selection is labeled Legacy cards active until changed.

The preset API is `/api/admin/native-store/layout-v2/preset` (GET) and
`/api/admin/native-store/layout-v2/preset/select` (POST with `revision` and
`preset: original|flexible`). Only the revision-checked `layout.source` selection
changes. Original resolves `store_default_v2` directly through V2 reconciliation
and projection. Flexible active/draft documents and their history are untouched.
The selected preset persists across restart. Publication or rollback in the
flexible editor activates that flexible publication normally. Legacy V1 restore
controls are hidden in the native layout manager; the older PC editor remains
available to its existing backend.

Validation: the native API test switches to Original, rejects stale/unauthorized
requests, restarts, verifies a V2 projection, switches back, and compares the
flexible draft, publication and history exactly. All 18 compiled-script tests
pass, including the Original projection rendering without a cached native scene.
V2 transport and 1,000-product codec/staging checks, TypeScript/Vite and combined
build pass. Native Store renderer, install helper and SMB library remain unchanged
from R16. Console test pending; artifact is
`build/combined-store/pkgmgr-store-13.60-r17.elf`.

## Revision 18: remove failed-attempt reload lockout

The launcher no longer creates or checks `attempt.pid`. An old unconfirmed load
cannot block a later explicit launch, including markers left by older builds.
Injection failures and ready timeouts report the failure and allow the user to
retry; they no longer require a reboot in their messages. No automatic resend
loop is introduced. Already-confirmed loaded modules retain their existing path,
and the transient lock still serializes simultaneous launcher operations.

Native Store and combined builds pass. All 18 compiled renderer tests pass.
Runtime retry on 13.60 remains to be tested. Original/Flexible preset behavior,
install helper and NAS backend are unchanged from R17.

## Revision 19 — Original layout and local artwork

Original now has its own five-tab, 35-section V2 preset. It uses the original
slot order and catalog pools, including the six-slide highlights carousel,
billboards, mixed-size mosaics, four-card shelves and five-column grids.
The admin preview and native views use the same geometry. The native views
keep backgrounds inside each row and use native text for headlines. The
original PC renderer's online artwork and generated title graphics are omitted.
Choosing Original preserves the saved Flexible draft, publication and history.

The first request for a background reads pic0.png on PS5 or pic1.png on PS4.
The package cache holds the source and each rendered size under art1-*.
A package with no usable backdrop uses icon0.png. Transient read failures
allow a later retry. The cache key includes the package path ID, modification
time, size, content ID and version. Clear the PKG Manager cache to reclaim
older variants or refresh replacements with identical metadata.

Host checks cover preset switching, a 1,000-package catalog, the compiled
renderer, concurrent image requests and offline reuse after a process restart.
Visual validation and controller focus on firmware 13.60 are pending.

## Revision 20 — Original banners, captions and compact actions

Original places game names below the six thumbnails and reserves the native
preview groups for the backdrop. Selected games gives each card its own title,
description and detail link. The 48px focusable text actions avoid the native
pill's minimum height. Flexible retains its existing controls and layout.

Single-game banners use sharp package imagery on the right with a soft fade
into the text area. Paired covers and cover-only banners use a heavily blurred
color field. Standard 8-bit non-interlaced RGB and RGBA backgrounds above the
icon decoder limit are downsampled in scanline bands. Package scans recognize
the desktop server's sce_sys paths. Existing art1-* source PNGs remain valid.
The first request for each size builds r20-*.png and ignores the old renders.
Existing missing-picture entries can be checked again after the parser change.

Host tests cover a stale R19 render, offline 4K migration, concurrent requests,
cache reuse on restart, compact action bounds and distinct detail links.
Visual appearance and controller focus still require testing on firmware 13.60.

## Revision 21 — Original carousel, grouped shelves and platform badges

Original uses a single featured image that follows thumbnail focus. Its preset
reserves platform-specific slots first, favors titles with wide artwork and
spreads featured games across tabs. The landing shelves group packages by game.
Browse all retains the full package list. The saved Flexible layout is unchanged.

The scanner uses the title ID, then the content ID, then the nearest PS4 or PS5
parent directory. Unknown platforms get no badge. Matching base games on both
platforms share a card and open a version picker. Updates and add-ons alone do
not create a second edition.

Shelf cards use cached 384 px covers with a retry against the original icon.
The existing background cache remains valid. Verify focus, artwork and shelf
visibility after scrolling and switching tabs on firmware 13.60.

## Revision 22 — All library, carousel previews and poster crops

In Original, Browse all opens a separate All page with twelve regular V2
cards per page. It starts with grouped games in title order. Select a sort
again to reverse it. Size starts largest first. In grouped mode size follows
the displayed base package (PS5 for a dual edition). Show packages lists
each package separately with its own size. Sorting by Type also switches to
packages. Next and Previous keep the current sort and mode.

Thumbnail preview groups pair each backdrop with the highlighted title.
Poster covers now fill the portrait frame by cropping from the center.
Only the poster cache version changed. The saved Flexible layout, install
helper and SMB library are unchanged.

Host tests cover the compiled renderer, requests for later pages, two
catalog sizes, recycled tile media, poster edges and offline cache reuse.
Verify controller focus and preview transitions on firmware 13.60.

## Revision 23 — Continuous All grid and local sorting

Original's Browse all links use a native expandable grid. Each ordering has
its own category ID. The local catalog supplies the ordered products at the
initial request, including every package in package mode. The native grid
owns scrolling and tile appearance. The 12-card pages are gone.

Where the Store passes a complete library view to React, a local state
update replaces its grid and control labels while keeping the screen ID.
If the mounted view cannot be identified, sort controls retain a working
view link. Opening All and game details still uses normal navigation.

The carousel has one backdrop again. Focus can come from a parent with
one identifiable thumbnail. Diagnostic builds record counters for focus,
grid rendering, sorts and fallback navigation. The console test should
include scrolling beyond 40 items and back, repeated sorting, switching
between games and packages, and moving across the six highlights.

## Revision 24 — Standalone All screen and carousel focus

On 13.60 the standalone grid captured React and received the complete
catalog, then timed out waiting for the optional image URL helper. The
two-second deadline now ends when the loader is identified. React rendering,
tile recovery and local sorting can run while the helper is still pending.

Carousel focus detection also checks parent component and zone IDs. The
diagnostic log distinguishes JS instances and records focus counters and
a fixed list of property names. No controller inputs or prop values are logged
by the new focus diagnostics.

Host tests simulate a late helper and an already queued timeout. On hardware,
check All after scrolling down and back up, switch sorts, then move between
highlights and check whether the backdrop follows the highlighted game.

## Revision 25 — Parent focus and separate All controls

The carousel observes focus handlers on React elements, JSX and clones.
It can also follow an identified thumbnail's focus flag or a parent's
focused zone. Only the latest queued focus signal should update the single
backdrop. A diagnostic sample records parent depths and a fixed list of
property names, without logging property values.

The All screen can accept sorts through a complete view or separately
mounted grid, heading and five controls. Split updates require one of each
before changing the grid and labels. An incomplete set retains the native
navigation action. The standalone image helper can still load late.

On 13.60 check the six highlights, then open All and try Size twice,
Platform, and Show packages. Confirm that the active sort arrow, title
order and game count agree. Check artwork beyond the first 40 tiles and
again after returning. Observe whether Back leaves All in one step.
Review carouselPath, libraryPath, parentSignals, pieces, splitSorts,
liveSorts, commits and sortFallbacks in the per-instance diagnostics.
