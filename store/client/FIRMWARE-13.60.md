# Store compatibility on firmware 13.60

Tested on one PS5 Pro running 13.60 with the existing jailbreak and a local
backend. Firmware 14.00 is not validated. The original 13.20 behavior has not
been retested on hardware by this contributor.

## Fixes and evidence

- **Blank tabs after Catalog ready:** the Store loader rejected a missing
  `storeExperience` cache entry, leaving an `{id, views: []}` placeholder.
  Recover only that exact missing-cache error using the validated local
  experience. Existing populated caches and unrelated errors retain their
  original behavior. A failed replacement restores the original cache.
- **Blank artwork after scrolling or returning to a tab:** recycled native
  tiles could retain loading flags and receive no media. Resolve their exact
  synthetic product ID from their props, supply missing `media.uri` and
  `pixelDensity: 2`, and clear the loading flags. Preserve existing media and
  handlers. Artwork remained populated after scrolling past the first 30
  items, back again, and switching tabs during console testing.
- **Identical default shelves:** define selections for all 35 automatic
  sections, including platform, base game, update and add-on filters. Backend
  preview and native selections share tested behavior; custom overrides remain.
- **Lost install rejection:** the Store connection waited 10 seconds while
  the downstream installer allowed 120 seconds. Give only the install request
  socket a 240-second wait and keep normal status waits short. A definitive
  rejection now reaches the existing Retry path instead of becoming uncertain.
- **Install feedback:** stay on the game page and show Added to Downloads
  after native acceptance. PS5 Downloads owns progress and completion feedback;
  percentage changes no longer replace the whole Store page. Show native error
  codes, with a storage explanation for `0x80B21104`.
- **Foreground startup:** bounded retries cover transient scene-sampler
  initialization failures. Unknown/occupied targets are not overwritten. The
  tested boot armed on its first attempt, so recovery from a transient failure
  itself remains hardware-unverified.

The final diagnostic payload reported a confirmed space rejection, Retry
enabled, no pending submission, and no queue freeze. After changing the PS5
installation destination and pressing Retry, the same payload session reported
native acceptance and active transfer (956301312 bytes at capture). The user
confirmed the expected game-page and Downloads behavior. Final installation
completion was not checked for this run.

The PR removes exploratory function capture, hydration scans, callback tracing,
and progress-text probes. Tile repair is enabled in normal builds rather than
depending on the diagnostic logger. The cleaned implementation is covered by
release-mode regression tests but has not yet been loaded on the console.

## Reproduce

1. Build the matching backend/client; use the existing documented setup and
   console startup procedure. No firmware or authentication changes are needed.
2. Open Store after Catalog ready. Check category selections, scroll beyond
   30 items, scroll back, switch tabs, and reopen Store. Check artwork throughout.
3. Submit once to a destination with insufficient space. Expect the storage
   message and Retry install after the native rejection.
4. Free space or change the destination, then press Retry once without
   rebooting. Expect Added to Downloads on the same game page and the native
   Downloads entry. Confirm eventual completion separately.

An uncertain response still does not authorize another submission: a missing
reply is not proof that the native installer rejected the request. Existing
installed-title restrictions, signed-in/foreground checks and request
authorization are unchanged.
