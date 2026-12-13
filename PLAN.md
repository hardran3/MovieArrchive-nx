# Movie Archive: Switch homebrew port

A port of the TypeScript movie library in `movie-archive/` to Switch homebrew: borealis for the screens, mpv on deko3d for the picture, and our own nostr client for the notes. Sections 1 to 3 are the state and the open work. The rest says how the code got this way and why, so the next change does not undo a fix.

## 1. Where we are

The app runs on the console. A start lands on Home, `X` opens All Movies, `A` opens the detail
screen, and `A` again plays the film in hardware decode with sound. A YouTube note plays too.

Every section below says what was checked on the console and what was not. Two things wait for a
console run: the red failure box is built but not seen, and no run has shown a saved place open the
picture at the saved second.

The files under `sdmc:/switch/MovieArchive/`:

| file | what it holds |
|---|---|
| `library.json` | the notes from the relays, a cache that a refresh rewrites |
| `state.json` | the place in each film, the seen marks and the stars |
| `config.json` | the relay and curator lists, the metadata relays for kinds 0 and 10002, and the cached outbox lists; a first start writes the defaults |
| `covers/`, `covers/small/` | the cover pictures and their small copies |
| `moviearchive.log` | the log of the last run, rotated to `.old` at 512 KB |
| `boot.txt` | written first at start, so a crash before the log is visible |
| `offline` | an empty file that stops every network call |

Every step is committed on `main`; nothing is pushed.

## 2. What next

In the order a viewer feels it. Each line says why and the first step.

1. **A failure on the screen.** Done in `137b89f`: `core/notice` keeps one line for a save, a
   refresh and a cover, and Home shows it in a red box. Not seen on a console yet. First step: start
   with the `offline` file on the card and read the lower right corner.
2. **Search in All Movies.** There is no search box in `ui/` or `activity/`. The borealis copy has
   `edit_text_dialog.hpp`, a text box on the screen, and the app does not use it yet. The filter
   belongs in `LibraryFilter`, so `filterAndSort()` keeps one path and the host test can check it.
   First step: add the word to the filter, then a header button that opens the text box.
3. **A provable update. DONE.** The build shows on the Settings screen (`Y` on Home), the log line
   and the screen take their words from the same `core/build_info`, and `switch/upload.sh` copies the
   `.nro` over FTP and reads it back from the card to compare the size and the sha256. A failed
   connect says so at once, so the console only has to be put in FTP mode.
4. **Tests for the failure paths.** `tests/notice_test.cpp` checks the latch, not the code that
   raises it. First step: a host test where a cover file cannot be made, and one where no relay
   answers, so the line comes from real code.
5. **The cover folder.** `covers/` never shrinks, and every 6 hour change asks for covers the card
   does not have yet. First step: count the files at start and drop the oldest ones over a cap.
6. **The age of the cache on the screen.** `librarycache::describeAge()` exists and no screen uses
   it. First step: show it next to the notice when the cache is older than a day, so an old library
   is visible even when a relay answered.
7. **The saved place on the device.** The player takes `start=` at once, but no run has shown a long
   film open at its saved second. First step: stop a film at 20 min, close it, open it again and read
   the time in the overlay.
8. **Fewer writes to the card.** The player writes `state.json` every 20 s. First step: write when
   the place moved 30 s or more, and always on pause and on close.

Items 2 and 3 are the next two.

## 3. How to build, test and install

Build: `cd switch && ./build.sh`. It runs CMake in the `devkitpro/devkita64` container, applies the
two borealis patches, and writes `switch/build_switch/MovieArchive.nro`.

Tests: `cd switch && ./tests/run_tests.sh`. A host build of `src/core` and the pure parsers: the
parser against captured notes, the library cache, the watch state, YouTube, the home shelves, and
the notice. A new source file must be added to the link line by hand, because CMake only globs
`src/*.cpp`.

Install: `./upload.sh [ip]`. The script copies `build_switch/MovieArchive.nro` to the console over its
FTP server, reads the file back from the card, and prints the size and the sha256 of both. A console
that is not in FTP mode is reported at once (one attempt, a 3 s connect timeout), so the answer is
"put the console in FTP mode", not a wait. `SKIP_CHECK=1 ./upload.sh` skips the read back. The same
copy by hand:

```
curl -T build_switch/MovieArchive.nro "ftp://<ip>:5000/sdmc%3A/switch/MovieArchive/MovieArchive.nro"
```

`nxlink` and netloader stop at 13,343,351 bytes, so a 27 MB `.nro` never lands that way and the old
build keeps running.

What to read: `sdmc:/switch/MovieArchive/moviearchive.log` over FTP. The build stamp, `cache: ...`,
`watch: ...`, the notice reasons and `CRASH` are the lines that matter. `--args -v` adds the borealis
debug view (FPS and log on the screen).

## 4. What the TypeScript app does today

Source: `movie-archive/` (React 19 + Vite + Tailwind, 2227 lines of app code).

| Area | File | What it does |
|---|---|---|
| Data source | `src/services/nostr.ts` | Opens relay WebSockets, fetches kind `1` notes from 4 curator npubs, fetches kind `0` profiles and kind `10002` relay lists, parses notes into movies |
| Selection | `parseMovieNote()` | `Title (Year)` regex, URL extraction, `archive.org/download/` detection, YouTube fallback, `t` tags as genres, `title` tag override, ignores reply notes |
| Social | `fetchSocialStats()` | Kind `7` reactions (likes) and kind `9735` zap receipts, batched 20 ids at a time |
| Player | `MovieCard.tsx` | HTML `<video>` for mp4, `<iframe>` for YouTube |
| Wallet | `LightningZap.tsx` | LUD-16 resolve, NIP-57 zap request, QR of the bolt11 invoice |
| Auth | `NostrAuthContext.tsx` | NIP-07 browser extension (`window.nostr`) |
| State | `App.tsx` | localStorage cache, incremental `since` sync, genre/sort/search filters |
| Settings | `SettingsModal.tsx` | Add/remove/enable curator npubs, reset to defaults |

Read this plan together with the source. The port keeps the logic and the look, not the code.

## 5. What changes on a Switch

| Web thing | Switch replacement |
|---|---|
| React + DOM | **Borealis** views and cells (C++17), deko3d or OpenGL ES backend |
| `nostr-tools` WebSocket | **mbedtls** TLS + **wslay** RFC 6455 framing, own NIP-01 client |
| `fetch`/JSON | **libcurl** (devkitPro `switch-curl`) + **jansson** |
| `<video>` element | **libmpv** (`switch-libmpv`) + FFmpeg `nvtegra` = **Tegra X1 NVDEC hardware decode** |
| YouTube `<iframe>` | **not possible** on Switch. Such items are listed with a "not playable here" badge, or hidden by a setting |
| `localStorage` | JSON files on `sdmc:/switch/MovieArchive/` |
| NIP-07 extension | **no browser extension**. v1 is read-only. See decision D1 |
| `qrcode.react` | `qrcodegen` (Nayuki, one C file, MIT) |
| npub decode | bech32 decode, no crypto needed |
| Event signing (kind 7, 9734) | cross-compiled `bitcoin-core/secp256k1` with schnorr module |

Known limit: the Switch panel is 720p and the SoC is a 2015 Tegra X1. Hardware decode covers H.264/HEVC/VP8/VP9/MPEG2 up to 4K. archive.org `.mp4` derivatives (640×480 or 720p H.264) are well inside that.

## 6. The stack (checked on this machine)

- Language: C++17, exceptions and RTTI on (borealis needs them).
- Build: CMake 3.31 + `devkitA64` gcc, inside the official `docker.io/devkitpro/devkita64` image (2.0 GB). Output `MovieArchive.nro`. Run `switch/build.sh`.
- UI: [xfangfang/borealis](https://github.com/xfangfang/borealis), cloned to `switch/library/borealis`, `PLATFORM_SWITCH=ON`, OpenGL/GLFW backend (the image has `switch-glfw`, `switch-mesa`).
- Playback: `switch-libmpv` 0.39.0 + `switch-ffmpeg` 7.1, which is built with averne's `nvtegra` NVDEC backend (confirmed: 45 `nvtegra` symbols in `libavcodec.a`). `hwdec=nvtegra`, fall back to `auto-safe`.
- Installed in the image and usable: `switch-curl` 7.69.1, `switch-mbedtls` 2.28, `switch-wslay` 1.1, `switch-jansson` 2.11, `switch-libjpeg-turbo`, `switch-libpng`, `switch-libwebp`, `switch-freetype`, `switch-libass`, `switch-libplacebo`, `switch-sdl2`.
- Network: `switch-curl` for HTTPS (archive.org metadata, LNURL), mbedtls + wslay for relay WebSockets.
- JSON: `switch-jansson`. Images: `switch-libjpeg-turbo`, `switch-libpng`, `switch-libwebp`.
- Storage: `sdmc:/switch/MovieArchive/` (`config.json`, `movies.json`, `profiles.json`, `covers/`).

## 7. Layout

```
switch/
  CMakeLists.txt
  MovieArchive.json            # nacp metadata
  resources/                   # icon, fonts, shaders (borealis)
  src/
    main.cpp
    app/                       # App, config, cache
    ui/                        # LibraryActivity, MovieGrid, MovieView, SettingsActivity, ZapActivity, KeyboardView
    nostr/                     # RelayClient (ws), NostrEvent, Filter, Json, bech32, signer
    media/                     # ArchiveOrg (metadata + file pick), Player (libmpv), MpvCore
    core/                      # MovieModel, MovieParser, Sorting, Filters  (no libnx deps: host-testable)
  tests/                       # host build of core/ with golden vectors from the TS app
```

Rule: `core/` never includes libnx, borealis or curl. It compiles on the host, so the parsing rules get tested on this Linux machine, not only on the Switch.

## 8. Milestones and their state

**M0 Toolchain and skeleton. DONE.** devkitPro in a container, borealis cloned, `switch/build.sh` produces `MovieArchive.nro` (7.8 MB, icon and romfs included).

**M1 Nostr read path. DONE.**

- `src/core/movie_parser.cpp`: port of `parseMovieNote()`, same regexes and `IGNORED_TAGS`.
- `src/core/bech32.cpp`: npub to hex and back.
- `src/nostr/nip01.cpp`: filter JSON, REQ/CLOSE, frame parsing (EVENT, EOSE, NOTICE, CLOSED, OK, AUTH).
- `src/nostr/ws_handshake.cpp`: base64 key, opening handshake, 101 check.
- `src/nostr/relay_client.cpp`: mbedtls TLS + wslay framing over `mbedtls_net`, CA bundle from `romfs:/cacert.pem`.
- `src/nostr/nostr_service.cpp`: `fetchLibrary()` reads kind 1 and kind 0 notes from every relay, pages with `until`, de-duplicates by id, sorts newest first, attaches curator profiles.
- `src/activity/library_activity.cpp`: temporary M1 screen that runs the read path on a worker and prints the count plus the first 8 titles.

Gate passed: `switch/tests/run_tests.sh` runs 39 checks. The parser matches the real TypeScript function on all **212 captured notes** (144 movies, 5 YouTube, 7 placeholder covers, tag genres, `title` tag override, replies skipped). A deliberately broken rule makes the test fail, so the comparison is sensitive.

One difference from the TypeScript: the C++ read path sends one REQ per relay with all curators together, and pages with `until`, instead of one REQ chain per curator. Same notes, far fewer connections.

**M2 Library UI. DONE (except search and the offline cache, moved to M2b).**

- `src/ui/movie_grid.cpp`: `MovieTile` (cover, title, year, `N likes   X sats`), `MovieRow` (6 tiles, recycled by the borealis `RecyclerFrame`, left/right focus stops at the row edge), `MovieGridDataSource`.
- `src/activity/library_activity.cpp`: header with genre and sort buttons, the grid below. The M1 debug screen is gone.
- Genre menu: genres used by 4 or more movies, plus "All". Sort menu: Latest, A-Z, Year, Likes, Zaps. Both use the borealis `Dropdown`.
- YouTube notes stay in the grid with a red "Not playable" badge.
- `src/media/cover_cache.cpp`: covers download with libcurl to `sdmc:/switch/MovieArchive/covers/<fnv>.jpg` and stay there for the next start. tmdb `/original/` URLs are rewritten to `w342` so a tile is about 30 KB, not 3 MB.
- `src/core/library_model.cpp` and `src/core/social_stats.cpp`: sorting, genre counts, sats formatting, cover file names and like/zap counting, all covered by the host tests.
- `src/nostr/nostr_service.cpp`: `fetchSocialStats()` reads kind 7 and kind 9735 in batches of 50 ids and fills the counters after the grid is already on screen.

The TypeScript grid, genre filter, sort rules, sats formatting and bolt11 amounts are now cross-checked in `switch/tests`: 60+ checks pass, including 12 invoices compared with `nostrService.getBolt11Amount()`.

Still open (M2b): title search with the on-screen keyboard, `movies.json` on the SD card so the grid shows with no network, and an incremental `since` scan.

**M2 original scope.** `LibraryActivity` with a scrolling grid of `MovieCard`-like cells (cover, title, year, like/zap counts), genre filter, sort menu (latest / A-Z / year / likes / zaps), search with the on-screen keyboard. Cache `movies.json` on SD, incremental `since` scan like `App.tsx`. Gate: build passes, and cached data renders when the network is off.

**M3 Playback. DONE.** Proven on the console: a film plays with picture and sound, the overlay shows the title, the bar and the time, and `B` closes it. A YouTube note plays the same way. The notes carry a direct link, so the `archive.org/metadata` step of the first plan was not needed and `ArchiveOrg::resolve()` was never written. The video path is sections 10 and 11; the overlay is section 12.

**M4 Settings. STARTED (2026-12-13), plan in `nostr.md`.** The screen exists: `activity/settings_activity.{hpp,cpp}` shows the version, the build date and time, and the card folder, and Home opens it with `Y` or with a tap on the `Y Settings` hint (section 18). That is the first half of item 3 in section 2. Milestones 1 to 4 of `nostr.md` are in: `core/config` keeps the relay list and the curator list in `config.json` on the card, written through the one safe write; the worker takes both from it; the relay and curator rows are on the screen, with on/off, remove, reset and a read of the card; and each curator's kind 10002 write relays (NIP-65) join the check, kept for a week in `config.json` and capped at twelve with `core/outbox`. A relay that does not answer costs a 4 s connect timeout and is skipped with 30 s / 5 min / 30 min of backoff (`core/relay_health`, in memory only), with the count above the relay rows. After the code review, one socket per relay stays open for the run, `fetchByFilter()` asks all relays at once, a request has a 15 s limit, the social batch is 25 with a 1 s linger, and the newest profile wins (`nostr.md` section 7c). Kinds 0 and 10002 are asked from the metadata relays of the config (`wss://purplepag.es`, `wss://directory.yabu.me`, `wss://indexer.coracle.social`) before our own, because a profile or a relay list often lives only there; kind 1 never goes to them. Still to come on this screen: curator list with enable toggle, add npub (text box + bech32 validation), remove with confirm, reset to defaults, relay list edit, cache size + clear. Same defaults as `DEFAULT_NPUBS`.

**M5 Social and zaps.** Read path first (likes, zap totals already in M2). Then, only if D1 is settled: signing with secp256k1 → kind 7 reaction "🍿", LUD-16 + NIP-57 zap request, QR of the invoice, receipt subscription for the "zap confirmed" toast.

**Optional.** Cover thumbnail cache with a size cap, resume position per movie, FPS/stats overlay.

## 9. Decisions

**D1 Sign-in.** A Switch has no browser extension. Options:
1. Read-only, no likes or zaps (simplest, safest). Zaps open the invoice QR read-only… which needs a signer too. So: read-only means no zaps either.
2. `nsec` typed on the on-screen keyboard, stored in `config.json`. Full likes and zaps, but the key sits in plain text on the SD card.
3. NIP-46 `nostrconnect://` QR, signed on the phone. Full features, no key on the console, but a lot more work.
**Decided: option 1 for v1.** The app is read-only. Likes and zaps are shown but not sent. Option 3 can come later.

**D2 YouTube items. Decided.** Keep them in the library with a "not playable here" badge (M2).

**D3 Renderer. Decided: OpenGL.** Settled by the toolchain, not by taste: the stock `switch-libmpv` has only `render.h` and `render_gl.h`, so mpv can draw through OpenGL only. Borealis therefore runs its OpenGL/GLFW backend and mpv uses `MPV_RENDER_API_TYPE_OPENGL`. A deko3d mpv path needs averne's patched mpv build (what Switchfin/NXMP ship), which is extra work with no gain for 480p-720p archive.org files. Recommendation: OpenGL. Keep in mind Switchfin has a `MPV_SW_RENDER` mode as a last-resort fallback.

## 10. Hardware decode: deko3d (2026-12-12)

Status: built and seen on the console. The player uses it, and the sound plays.

SwitchWave (`github.com/averne/SwitchWave`) is the reference. Its `mpv.conf` uses `hwdec=nvtegra`, and the nvtegra hwdec driver lives in `video/out/hwdec/hwdec_deko3d.c` of averne's mpv fork. It is a **deko3d** interop driver, so hardware decode needs mpv's deko3d renderer. The stock Switch libmpv has no nvtegra hwdec and no audio output at all.

Decision: go to deko3d. Pieces:

1. **Done:** `switch/build-mpv.sh` clones `averne/mpv` and `averne/libuam`, builds libuam with meson and mpv with waf, and installs `switch/third_party/mpv-install/lib/libmpv.a` (15.6 MB) with `--enable-deko3d --enable-hos-audio --disable-gl --enable-libmpv-static`. Build notes: needs `meson python3-mako bison flex` from apt (image has no pip), `CC/CXX/AR/LD` set to the cross tools, `-specs=$LIBNX/switch.specs` in LDFLAGS, and `-D_POSIX_VERSION=200809L` in CFLAGS (mpv's POSIX probe). ffmpeg stays the devkitPro 7.1 portlib, whose `ff_hwcontext_type_nvtegra` and `ff_h264_nvtegra_hwaccel` are what the driver uses.
2. **Done:** borealis builds and links with `-DUSE_DEKO3D=ON`; `build.sh` always passes the flag. glide/GLFW is gone, `deko3d` is in `APP_PLATFORM_LIB`, and the three nanovg shaders are compiled with `uam` into `resources/shaders/*.dksh` (gitignored) and packed into romfs. The GL player (`activity/player_activity.cpp`, `media/mpv_player.cpp`) is left out with `-DMA_NO_PLAYER`; a tile click shows a dialog until step 3.

   Device check (build stamp `Dec 12 2026 02:07:09`): the grid loads 529 movies on deko3d, scrolling through rows 0-7 pulls covers and social counts, no crash, clean exit. Applet type is 0, as before.
3. **Done, in the build:** `activity/player_activity` and `media/mpv_player` use `MPV_RENDER_API_TYPE_DEKO3D`. mpv draws straight into the framebuffer that borealis presents (`SwitchVideoContext::getFramebuffer()`), so no nanovg image is needed at all: the UI just draws on top. Order per frame: borealis submits the clear, the video view signals `readyFence` on the borealis queue, mpv waits for it on its own queue and renders, then the borealis queue waits for mpv's `doneFence` before the UI command list, so nanovg lands above the video. Player views are transparent so nothing covers the video. Options: `hwdec=nvtegra`, `hwdec-codecs=h264,hevc,vp8,vp9,mpeg2video,mpeg4,vc1,mjpeg`, `vd-lavc-dr=yes`, `ao=hos` (falls back to `null`), `vo=libmpv`.
   Linking: the image's pkg-config keeps its own search path and always picks stock `switch-libmpv`, so `CMakeLists.txt` links `${MPV_PREFIX}/lib/libmpv.a` and `libuam.a` by path, with the library list copied from its `mpv.pc` (plus `lzma` and `zstd`, which libarchive needs).
   Device tests so far: audio plays; with a ready fence handed to mpv nothing renders at all; without it the video appears but flickers because the clear and mpv's queue race. The `getQueue().waitIdle()` variant lost the video completely (only a flash when the player closed). Now the code uses the fence pattern from the working switchfin player: the view signals `readyFence` on the borealis queue after the clear, mpv waits for it on its own queue, renders into the current framebuffer, and then the borealis queue waits for mpv's `doneFence` before the nanovg draw and the present. No CPU wait, no `waitIdle`. Also `MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME = 0` plus `video-timing-offset=0`, and no `ADVANCED_CONTROL`. Frame size = view points x `Application::windowScale` (1280x720 points x 1.5 = 1920x1080 docked, x 1.0 = 1280x720 handheld).

   **Video was invisible, and why (2026-12-12):** a readback probe (`dkCmdBufCopyImageToBuffer` of a 32x32 patch, later removed) showed the video pixels were in the frame we draw, but the frame on screen was flat `31,34,39`. That is `brls/highlight/background`: borealis fills the focused view with it in `View::frame`. The player root is focused and full screen, and nanovg records that fill before the video view draws, so it executes after mpv's GPU write and covers the video. The title bar and hints are recorded after, so they stayed visible. Fix: `root->setHideHighlight(true)` in `PlayerActivity::createContentView()`. Also: mpv now redraws the last frame on every UI frame (60 Hz UI, 24 Hz video), so the picture does not blink out between video frames. Confirmed on device: the video shows with sound.

   **Deploy note:** nxlink/netloader stops at 13,343,351 bytes (48%), so a 27 MB `.nro` never installs and the old build keeps running. Use the Switch's FTP server instead: `curl -T build_switch/MovieArchive.nro "ftp://192.168.0.78:5000/sdmc%3A/switch/MovieArchive.nro"` (anonymous, ~3 s, verified by listing the directory).
4. deko3d API notes: this deko3d has **no** `dkFenceInitialize` (zero-init `DkFence` is enough), `DkImage` has no size accessors, and borealis has no `Application::getVideoContext()` (use `getPlatform()->getVideoContext()`). Framebuffer size comes from `appletGetDefaultDisplayResolution`. A focused borealis view paints `brls/highlight/background` over itself, so any full screen view that must show something drawn outside nanovg needs `setHideHighlight(true)`.

## 11. The player: the video path

Status: the player in the build is the deko3d one (section 10), and it plays picture and sound on the
console. The paragraphs below are the first try, the OpenGL player, which `-DMA_NO_PLAYER` leaves
out. They stay because the curl stream and the `mahttps://` protocol in them are still in use.

- Graphics path: PLATFORM_SWITCH with `USE_DEKO3D=OFF` builds borealis with `lib/platforms/glfw/glfw_video.cpp` and nanovg for OpenGL 3 (`glad` + `glfwGetProcAddress`). There is a real GL context, so `mpv/render_gl.h` works.
- `media/mpv_player`: mpv handle (`vo=libmpv`, `hwdec=auto-safe`, `ao=null`, `msg-level=all=warn`), OpenGL render context made on the first `render()` call (GL context is current inside a view's `draw`), 1280x720 FBO + texture, FBO/viewport saved and restored around `mpv_render_context_render`.
- `activity/player_activity`: full screen `VideoView` (letterboxed `nvgImagePattern` over the mpv texture) plus a top bar with title, time and decode mode. A play/pause, Left/Right 10 s, LB/RB 60 s, B back.
- `MovieTile` stores its `Movie` and opens the player on A. YouTube notes open a dialog instead (they are not playable here).
- `switch-libmpv` 0.39.0 has **no audio output** (only "Null audio output"), so sound is off. Audio needs a custom mpv build with a libnx audren AO, or a separate decoder path.
- The Switch ffmpeg in devkitPro is built without TLS: "https protocol not found, recompile FFmpeg with openssl...". mpv therefore failed all `https://` links with `end of file (reason 4)`. Fix: `media/curl_stream` registers the `mahttps://` protocol through `mpv_stream_cb_add_ro`, and reads with libcurl (`CURLOPT_CAINFO romfs:/cacert.pem`, seek by `CURLOPT_RESUME_FROM_LARGE`). `MpvPlayer::start` rewrites `https://` to `mahttps://`.

## 12. The player overlay (2026-12-12)

Status: built (`c94c25d` adds the any-input show). The steps below are the record of the work.

Goal: a bottom overlay with poster, title, progress bar and time; hints under it; it hides after a timeout; touch controls in handheld mode.

### Layout (1280x720 points, bottom of the screen)

* Panel: full width, about 150 points high, background `nvgRGBA(0,0,0,200)`, rounded top corners.
* Poster on the far left: 84x120 points (2:3), rounded 6, from `CoverCache` with `movie.coverImage`; a dark box shows while it loads or when there is no cover.
* Right of the poster, in one column that grows:
  1. Title, 20 pt, one line, cut with "..." when long.
  2. Progress bar: 6 points high, rounded, grey track, accent fill, small knob at the play head.
  3. A row under the bar: time `12:34 / 1:30:02` on the left, player state (`Loading...` or `Decode: nvtegra`) on the right.
* Control hints under the panel: 13 pt, grey, `A play/pause    Left/Right 10 s    LB/RB 60 s    B back`.
* All of it is one view, so it hides and shows as a unit.

### Show and hide

* Visible at start and after any input: button, stick or touch.
* Hides 3 s after the last input while playing, and comes back on any input, mapped or not: the overlay reads the pad itself, buttons and sticks, each frame. Stays visible while paused.
* Fade in and out over 150 ms with `View::setAlpha`.
* Timer: a small `brls::Ticking` that counts up and calls back when it reaches 3 s. Every action handler and every touch resets it.

### Progress bar

* New `ProgressBarView : brls::View` that draws the track, the fill and the knob with nanovg. It reads `position()` and `duration()` from the player every frame.
* Seek: Left/Right 10 s, LB/RB 60 s (already there), now with `allowRepeating = true` so a held button keeps seeking.
* New `MpvPlayer::seekTo(double seconds)` for an absolute seek.

### Touch (handheld only)

* Tap on the video: show the overlay when hidden, hide it when shown. `TapGestureRecognizer` on the root.
* Tap on the progress bar: seek to that point (x / bar width x duration).
* Drag on the progress bar: scrub; seek when the finger lifts. `PanGestureRecognizer` with `PanAxis::HORIZONTAL`.
* Tap on the left or right third of the video: seek -10 s or +10 s.
* The console has no touch screen, so this only matters in handheld mode; borealis switches the input type by itself.

### Files

* `switch/src/ui/player_overlay.{hpp,cpp}` (new): `PlayerOverlay` (panel, poster, title, bar, time, hints) and `ProgressBarView`.
* `switch/src/activity/player_activity.cpp`: use the overlay, add the timer, the gestures and the seek actions.
* `switch/src/media/mpv_player.{hpp,cpp}`: `seekTo()`.

### Steps

1. Overlay layout only: poster, title, bar, time, hints. No timeout, no touch.
2. Timeout and fade.
3. Seek from the bar and held buttons.
4. Touch: tap to show or hide, tap and drag on the bar, tap left or right to jump.

### Checks

* Build after each step. Device check: poster and title show, the bar moves with the video, the overlay hides after 3 s and comes back on any button, a tap on the bar seeks, a drag scrubs, and the hints stay under the panel.

### Risks

* Touch gestures on the root may fight the focus system; test on the console in handheld mode.
* The poster comes from the cover cache, so it is usually already on the SD card from the grid.

## 13. Watch state, resume and favorites (2026-12-12)

Status: built and seen on the console. `state.json` now lands on the card (`32e9f89`).

Three small features share one store, and a new detail screen holds their buttons. Nothing here touches `library.json`: that file is a cache of the relays and is rewritten on every refresh, so watch state must live in its own file.

### Store

- File: `sdmc:/switch/MovieArchive/state.json`. Small: one record per movie that was played or starred.
- Write: `.tmp` then rename, same as `library_cache.cpp`. The card can lose power mid write.
- One record: `{ key, positionSeconds, durationSeconds, watched, favorite, updatedAt }`.
- Key for the record: the YouTube id when the note has one, else the video link, else the note id. A reposted note keeps the same progress. The note id alone would lose it.
- Load once at start into memory; save when a value changes, at most every 20 s during playback, and at once when the player closes.
- One rule, `watchstate::canResume()`: a record is resumable when it is not seen, its `position` is above 0 s, and it is not past `kWatchedFraction` (90%) of the length. There is no minimum. The Continue shelf, the `Watching` badge and the detail screen all ask it, so a film in Continue always offers `Continue at <place>`.

### Resume (feature 2)

- `A` on the detail screen plays from the saved time: the button reads `Continue at 12:34`. mpv takes the time with a `start=` option, so there is no seek after the load.
- `X` reads `Start over` and is only there when a saved time exists. It clears the saved time and plays from 0.
- No stick presses anywhere. Controls live on the detail screen only.
- Position is read from `MpvPlayer::position()` and `duration()`, which the overlay already reads every frame.

### Watched (feature 1)

- A movie counts as watched when playback reaches `kWatchedFraction` of the length, or when mpv ends. The record gets `watched = true` and the position is cleared. The player and `canResume()` read the same constant, so the seen mark and the resume cut are one number.
- The tile shows a small tick in its corner, and the same `state.json` tells the row which covers have one.
- A new sort choice `Unwatched first` puts watched movies at the end. Same list code as the other sorts.

### Favorites (feature 3)

- `Y` on the detail screen toggles the star, and the tile shows it. No stick presses.
- A header button `Favorites: Off/On` (touch and `L` button) filters the grid to starred movies. It works together with genre and sort.
- The filter lives in `LibraryFilter`, so `filterAndSort()` keeps one code path and the host test can check it.

### Detail screen with a check and a preload (feature 4)

`A` on a cover now opens a detail screen instead of the player. It answers "can this play, and do I want options?" before a single frame is shown, and it holds the buttons that used to be stick presses.

Contents: the cover, the title, the year, the curator, the genres, the likes and zaps, and a status line. Under it, the buttons:

- `A` — `Play`, or `Continue at 12:34` when there is a saved time.
- `X` — `Start over`, only shown when there is a saved time.
- `Y` — `Add to favorites` / `Remove from favorites`.
- `B` — back to the library.

While the screen is open a worker checks the link:

- A YouTube note: run the same resolve the player uses, then ask the media link for its first 64 KB with a closed range. A 200 or 206 means the video is there.
- A direct link: only the 64 KB range request.
- The status line says `Checking the link`, then `Ready` with the quality (`720p`), or the reason: `YouTube: Sign in to confirm your age`, `The server did not answer`, `No picture this console can decode`.
- When it fails, `A` still works: it retries. `B` always returns to the grid.
- The checked link is kept for the player, so `A` skips the resolve: that is about 3 s saved on the first note. If the link is older than 30 s when `A` is pressed, the player resolves again.
- The check stops when the screen closes. Nothing is left running behind the grid.

After `A` the player still shows a short loading view until the first frame, with the same text style. That is the only place a failure can still appear, and it shows the reason with `B: back`.

This is the first milestone, because the other milestones put their text and their buttons here.

### Milestones

Each milestone builds and can be checked on the device alone. Commit per milestone.

1. Detail screen: new `activity/detail_activity.{hpp,cpp}`; `A` on a tile opens it. Play, back, and the cover, title and info. No check yet. The player keeps its short loading view.
2. `core/watch_state.{hpp,cpp}`: record struct, load, save, lookup, update. Host test for the file format, a broken file and a missing file. Mirror the cache test.
3. Check and preload on the detail screen: the worker, the status line, and the kept link for the player. This is the milestone that makes `A` start fast.
4. Resume: `Continue at`, `Start over`, `start=` in the player, save every 20 s and on close.
5. Watched: mark at 90% and at the end, `Seen` and `Watching` on the tile, `Unwatched first` sort. Done.
   A film also counts as seen when mpv ends it, even below 90%: the player checks the end first and saves the length as the place.
6. Favorites: `Y` on the detail screen, star on the tile, header filter button. Done.

All six milestones are in `78cbe8a` (1-5) and the favorites commit. On the Switch the `L` shoulder is `brls::BUTTON_LB`.

### Risks

- A press of `A` now costs two presses to start a film. That is the price of the options, and the check makes the second press start faster.
- The check spends a little data even when the screen is closed again: the resolve plus 64 KB. That is a fair price and it is capped.
- The checked link can expire. It is used only when it is under 30 s old; else the player resolves again.
- A note that is reposted with a new link keeps no progress, by design of the key.
- Writes: at most one small file write per 20 s of playback, and one per close. The video data still never touches the card.
- `state.json` grows with use. Cap it at the 500 newest records; beyond that is not useful. A starred film is never dropped by the cap: the star is the viewer's choice, so the cap falls on the records that only hold a place.
- The playback clock is not available before the file is loaded. The resume value is read from the store, not from mpv, so this is no problem.
- The loading view must not hide the video of a movie that opens at once. It is removed on the first frame, and mpv writes that frame under the UI.

### One rule for "in progress" (2026-12-12)

The shelf took any place above 0 s and the detail screen needed 30 s, so a film stopped at 16 s showed in Continue and offered only `Play`. `watchstate::canResume()` now holds the rule for both, and `resumePosition()` is `canResume() ? position : 0`. `home_sections.cpp` uses it for the shelf, so the two can never disagree again.

### Review of the one rule (2026-12-12)

- The `Watching` badge had its own test, `position > 0`. A film at 97% showed the badge and was not on the shelf, and its detail screen said `Play`. It asks `canResume()` now.
- The seen mark was 90% in the player and 95% in the rule. `kWatchedFraction` is the one number: the player marks the film seen at it, and `canResume()` refuses a place past it.
- `canResume()` is one expression, and `continueList()` returns early when the store is empty.
- Checked every screen: the detail screen asks `resumePosition()`, the player only writes the record, and the covers only read the badge. `watch_state` holds the rule for all of them.

## 14. The library cache on the card (2026-12-12)

Nostr cost per start: 5 relays, about 1,300 notes, then social batches (about 60 s).

* `core/library_cache.{hpp,cpp}`: `Snapshot {movies, profiles, savedAt, newestNote}` in `sdmc:/switch/MovieArchive/library.json`, written to `.tmp` then renamed. `merge()` adds what the new fetch does not have (new copy wins on the same id), sorts newest first, and keeps the newest `created_at`. `describeAge()` prints "5 min ago" and so on. `load()` refuses a broken file, so the app falls back to the network.
* `LibraryActivity`: `loadCachedLibrary()` fills the grid before the worker starts. The worker asks the relays only for notes newer than `newestNote`; a full fetch happens when the cache is older than 7 days (`kFullRefreshSeconds`). After the library fetch and again after the social fetch it saves. Logs: `cache: loaded N movies, saved X, newest note Y`, `library: new notes only, cache saved X, asking since N`, `cache: saved N movies ...`.
* Offline switch: if `sdmc:/switch/MovieArchive/offline` exists, no worker starts at all (no sockets), grid from cache only.
* Host test `tests/library_cache_test.cpp`: round trip, merge, newest copy wins, age text, broken file. Run with `./tests/run_tests.sh`.

## 15. Files on the card: one write (2026-12-12)

Every file this app writes goes through one place, `core/safe_write.{hpp,cpp}`: `writeText()` for
text, `replaceWith()` for a file that is already there. The card refuses a rename onto a file that is
there, and that one fact broke the places, the cache and the covers in three different ways. The two
paragraphs below are the record of it; the rule itself is in the code, once. `core/notice` shows a
failure on the screen (section 16).

### The state file could not be replaced (2026-12-12)

`state.json` held one old record and never changed, so every place was lost on a restart. The cause was the write: `watch_state::save()` wrote `state.json.tmp` and called `rename()` onto the file that was already there. The console's file service refuses that (`fsdev_rename` calls `fsFsRenameFile` and maps the failure to `EEXIST`), and the code only wrote a `remove` of the temp file, so the save failed in silence. The first save of the day worked because `state.json` did not exist yet.

`save()` now removes the old file before the rename, and writes the file straight if the rename is still refused. A failed save is no longer silent: `watchstate::lastSaveError()` says what went wrong, and the player and the detail screen log `watch: the state file did not save (...)`. `tests/watch_state_test.cpp` checks that a second save over an existing file keeps the new place.

### One write for every file (2026-12-12, after the state file)

The same write was in two more places, and one of them mattered just as much:

- `library_cache::save()` (the `library.json` that grows with every new film) did remove the old file first, but if the rename was refused after that, it deleted the temp file and returned false: `library.json` was gone and the new list never landed. The caller did log `cache: cannot write`, so it was not silent, but a refresh could lose the cache.
- `cover_cache.cpp` renamed its `.part` file onto the cover without removing the cover that was there. A cover that had to be fetched again (an empty or cut file) was never replaced, and the `.part` was thrown away.

`core/safe_write.{hpp,cpp}` now holds the one write: `writeText()` puts the text in `<path>.tmp`, calls `replaceWith()`, and writes the file straight if the rename is still refused; a failure says why. `replaceWith()` is the one rule for a file that is already there: a plain rename first, then the old file removed and the rename again. `watch_state::save()` and `library_cache::save()` call `writeText()`, so the two cannot drift apart. `cover_cache` and `covertexture::writeSmall()` call `replaceWith()` and `writeText()`. A cover that cannot take the place of the old one is thrown away and fetched again on a later start: a cover is a cache, so it does not need the copy step that the other code has. `tests/library_cache_test.cpp` checks that a second save over an existing file keeps the new list.

The small cover copies were the last direct write: `covertexture::writeSmall()` wrote `covers/small/<name>.jpg` with a plain `fopen`, so a write that stopped halfway left a small file the app then found and used. It calls `safewrite::writeText()` now, so a cut write leaves the old small copy in place.

## 16. What failed goes on the screen (2026-12-12)

The log is on the card, not on the screen, so a save that failed for days was invisible. `core/notice.{hpp,cpp}` keeps one short line for each kind of work that can fail: the places (`watchstate::flush()`), the library file (`librarycache::save()`), the refresh (`runWorker`, when no relay answered, a count that `fetchLibrary` now gives), the covers (`CoverCache`) and the settings file (`config.json`, when it cannot be read or written, `Kind::Config`). A line stays until the same kind of work works again, so a failure is not lost between two frames, and the log keeps the reason. Home shows the line in a small red box in the lower right, next to the hints and over the covers: it takes no room and no focus, and `tickHints()` copies the words in each tick. `tests/notice_test.cpp` checks the line, the second failure and the clear.

A small copy that is already bad is not kept either: `decode()` reads it, sees that libjpeg cannot read it, and makes a new one from the big cover.

Still open: only Home draws the box. The player and All Movies show nothing, and `core/notice` is the only place the words live.

## 17. The Home screen with sections (2026-12-12)

The app starts on a **Home** screen of one-row shelves. It has no header. The current grid becomes the **All Movies** screen, which keeps the genre, sort and favorites controls. A cover still opens the detail screen, and `A` there still plays.

### The shelves, top to bottom

1. **Continue watching** — always the first shelf, above Favorites. Every film that is not seen and has a saved place of 1 s or more, newest place first, 10 covers. There is no minimum: the point of the shelf is to take the viewer back to the film they stopped, even if it is one film, and even if it stopped early.
2. **Favorites** — the starred films, the newest star first, 10 covers. A star whose note has left the library is skipped, and with no star the shelf is not there.
3. **Newest** — the 10 newest notes by `createdAt`, newest first.
4. **Top rated** — only films with more than 0 likes or more than 0 zaps take part. The top 25% of the films with likes, joined with the top 25% of the films with zaps, without doubles, shuffled, 10 covers. The row is not topped up and it is not filled from below: a small join gives a short row, and a film with no like and no zap never shows.
5. **Genre shelves** — 6 genres that hold 10 or more films, in a random order, 10 random films from each.

A shelf with no films is not shown, title and all: Home starts with Newest when nothing is in progress and nothing is starred. Ten shelves at most. Three shelves show at once; the rest is a scroll.

### The screen has no header

- The first shelf starts at the top of the screen, with 10 points of air above its title.
- No title bar, no movie count, no Genre, Sort or Favorites pills. Those stay on All Movies.
- The loading and error text floats: `Loading from the relays` in the middle of the screen, over the covers, until the first shelf is ready. Then it goes away.
- Control hints float above the covers in the lower left corner: a small dark box with `A Open`, `X All Movies`. They are not focusable and they draw over the tiles, so they take no room from the shelves. The box is 28 points high, 12 points from the left and bottom edges, and it fades out 5 s after the last button press, like the player overlay.
- All Movies keeps its own header, since that is where the controls live.

### Sizes: 10 covers and 3 shelves on a 720 point screen

- 10 tiles per shelf, one row, no wrap. Each tile is 128 points wide, the cover 116x174 (the same 2:3 shape).
- Under a cover there is one line: the title, 13 points. The year, likes and zaps lines are not drawn on Home. They stay on All Movies, where the covers are bigger.
- A shelf is 228 points: title 28, cover 174, title line 20, air 6. Three shelves take 684 of the 720 points, so three shelves and a hint of the fourth show at once.
- The badges stay: YouTube, `Seen`, `Watching`, the gold star. They are made smaller for Home (10 point text, 3 point padding).
- `MovieTile` gets a compact mode for Home: no meta and stats lines, smaller badges. `movie_grid.hpp` gets the Home sizes next to the All Movies sizes.

### The six hour change

- One number decides the shuffle: `bucket = floor(unixNow / 21600)`. It changes at 00:00, 06:00, 12:00 and 18:00.
- The picker is a plain function: `buildHomeSections(movies, watchStore, bucket)`. The same library and the same bucket always give the same shelves, so a refresh after playback does not move the random shelves; only the Continue shelf changes.
- The bucket is read when the screen is built and on `onResume` (back from the player or from All Movies). No timer: a shelf changes under your finger only if the bucket rolls over while you are away.
- The shuffle is a small own generator (xorshift on the bucket), so it is easy to test and it writes nothing to the card.

### Rows built from the watch state

- The Continue shelf needs a note for each record: map `keyFor(movie)` to the note, skip a record whose film left the library, and skip `watched` ones.
- A repost (two notes, one video) is shown once per shelf: a shelf keeps one note per key.
- Nothing on Home is filtered by genre, sort or favorites. Those stay on All Movies, where they already work.

### Screens and buttons

- New `activity/home_activity.{hpp,cpp}` starts first. `main.cpp` pushes it instead of `LibraryActivity`.
- New `core/home_sections.{hpp,cpp}` holds the picker and the shelf struct, so the host test can check it without the UI.
- New `ui/home_grid.{hpp,cpp}`: one `RecyclerCell` per shelf (a title and a row of up to 10 compact `MovieTile`s), on the same `RecyclerFrame`. `getNextFocus` keeps left and right inside the shelf; up and down go to the shelf above or below.
- `X`, and the floating `X All Movies` hint, switch to the All Movies mode, which is the same screen. `B` there goes back to Home. `Y`, and the floating `Y Settings` hint, push the Settings screen (section 18).
- Home shows the detail screen on `A`, as the grid does now. After a film, `B` in the player lands on Home.

### Milestones

1. `core/home_sections` with a host test: the three fixed shelves, the caps, the de-duplication, the genre threshold, the same answer for the same bucket and a different answer for the next one. Done. Likes and zaps often point at the same films, so the top quarter can be a small set; the row is then topped up with the next best, so it is never short.
2. `MovieTile` compact mode and `ui/home_grid` with the Home sizes; one shelf first, then the fixed three. Check on the device: three shelves on screen, the scroll, the focus, the covers. Done: `MovieTile(true)` is the compact tile and `ui/home_grid.{hpp,cpp}` holds `HomeShelfCell` and `HomeDataSource`, on a `RecyclerFrame` with 10 tiles a shelf. A shelf is 232 points (28 title + 174 cover + 20 title line + 10 air), so three fit on 720. Left and right stay inside a shelf; up and down go to the next shelf. The screens are wired in milestone 3, so this is not on the device yet.
3. Home first, All Movies behind it, `B` back. Check on the device: start, `X`, `B`, open a film, play, `B` lands on Home. Done, with one change: Home and All Movies are the two modes of `LibraryActivity` and not two activities, because one mode switch keeps the loaded library. A second activity would fetch the 500 notes again on every `X`. `showMode()` swaps the two views, moves the status text and the focus, and the worker is started once. The dev mode name in the log is `activity: home shelves` or `activity: all movies`.
4. The Continue shelf reads the watch state, the buckets are read on `onResume`, and the floating hints fade. The shelves read the watch store and the bucket is read on every refresh. The hints fade on their own 40 ms timer, not on a draw: a view with no alpha is not drawn, so the first version, which read the pad in its draw, could never come back. The timer reads the buttons and the sticks, so any input brings the box back, mapped or not, and a return from All Movies shows it for another 5 s. A tap on the faded box only brings it back.
5. Sixth genre shelf, `PLAN.md` and the log lines kept current.

### The costs of this screen

1. **Covers are small.** 116 points wide on 1280 is about a third of the old cover. A title is one line, so a long title is cut. This is the price of 10 covers and 3 shelves; All Movies keeps the big covers.
2. **Nine shelves means scrolling.** Three show at once. That is fine if the Continue shelf is at the top: the usual action is the top shelf and the second one.
3. **A film can move or leave.** A top-25% pick rotates out for 6 hours, and a genre shelf shows 10 of maybe 60. All Movies is always the complete answer, and the `Likes` sort is the stable order.
4. **Covers keep coming.** Each 6 hour change asks for covers the card has not drawn yet. They are cached in `sdmc:/switch/MovieArchive/covers`, so the cost is bandwidth, not the card. The folder never shrinks today; a later cleanup could drop the oldest files.
5. **Reposts.** De-duplication by watch key means one video, one cover, in each shelf. The same film can still appear in two shelves (Newest and a genre), which is normal for this kind of screen.
6. **A row with 3 films.** A short Continue shelf is not padded; it just ends, and the focus moves on to the next shelf.
7. **Memory.** The cover store keeps up to 400 pictures at 270 px wide, which is more than a 116 point cover needs. After Home is in, the texture width can drop to 200 if the device shows a gain; it is a one line change.
8. **No search.** Home has no search box and the console has no keyboard, so the genre and sort controls on All Movies stay the way to find something.
9. **The floating hints sit over a cover.** In the lower left they cover part of the third shelf. They fade after 5 s, and they come back on a button press.

## 18. The Settings screen (2026-12-13)

Status: Home opens it with `Y`, or with a tap on the `Y Settings` hint. The build stamp and the relay
rows were seen on a console; the three tabs are new and have not been seen yet.

`activity/settings_activity.{hpp,cpp}` draws a titled screen with three tabs on a `brls::TabFrame`, a
status line under them and the keys that work along the bottom. `core/build_info.{hpp,cpp}` holds the
version, the date and the time, so the first line of the log and the screen cannot disagree about
which `.nro` runs.

The tabs, with the names in a sidebar on the left:

- **General** holds the version, the build stamp, the folder, `Curators  4, 4 on` and `Relays  5, 5 on`
  (a press on either count opens that tab), `Read the lists from the card` and `Reset the lists to the
  defaults`. A line under them says that a list edited over FTP comes in without a restart.
- **Curators** holds one row for each curator: the kind 0 name with the start of the npub under it
  (`npub1tn2lsp...chmc3`), or the npub alone when the library has no profile for it. `A` turns one on
  or off and `X` removes it, as on Relays. The names come from the profiles of the library that is in
  memory, which Home hands to the screen, so no library file is parsed for them.
- **Relays** holds one row for each relay, with `On` or `Off` on the right.

A row:

- `A` turns the focused relay on or off, or runs the General row. The row changes at once and the file
  is written.
- `X` removes a relay, after a `brls::Dialog` asks first. The remove runs from the dialog, so the row
  that answered `X` is never deleted inside its own handler; the rows are made again after it.
- `B` goes back, but through the sidebar: `brls::TabFrame` gives the sidebar the focus on the first
  press, and the next press leaves the screen. `LEFT` reaches the sidebar too.

`LB` and `RB` move between the tabs from anywhere and put the focus on a row of the new tab, so the
screen never leaves the viewer in the sidebar. The screen opens on the first tab, General. Every change
is written at once, and a write that fails says so on the status line and in the red box of Home
(`Kind::Config`).

The sidebar is 180 points wide, not the 410 of the theme, and its air is cut with it: the theme keeps
80 points free on the left of the column, 40 on the right, and 70 point items, so a narrow column had
no room left for the words. `setSidebarStyle()` sets `brls/tab_frame/sidebar_width` to 180,
`brls/sidebar/padding_left` to 16, `padding_right` to 8, `padding_top` and `padding_bottom` to 6,
`item_height` to 52, `item_font_size` to 20 and `item_accent_margin_sides` to 6. It runs before the
frame is made, because the frame and its items read these numbers when they inflate. The numbers are
global, so any later `brls::TabFrame` is narrow too; that is the shape this screen wants.

The worker reads the file once, when the screen is built, so a new list is used at the next start.
The screen says that in its status line.

Two things the console showed on 2026-12-13:

- The rows did not take the focus when the screen opened; the first press of `RB` did it. The frame
  that holds the rows sets its content in its first layout, one frame after the screen asks, so
  `focusFirstRow()` now asks again for up to five frames, one each 60 ms, as the Home shelves do.
- The screen is tabbed, because two lists and the build stamp do not fit one screen: `General`,
  `Curators` and `Relays`, on a `brls::TabFrame` with the names in a sidebar. The whole-list actions
  moved to General, so the shoulder buttons are free for the tabs. The plan and the key list are in
  `nostr.md` section 4, milestone 2b.

The curator list comes next (milestone 3 of `nostr.md`), then the cache size with a clear button. Each
of them must say on the screen when it fails, as section 16 does for the files.

The relay list, the curator list and the curator outbox relays (NIP-65) are planned in `nostr.md`,
with the config file they need and the rule for a relay that does not answer.

## 19. Covers and the grid scroll (2026-12-12)

The cover grid was jerky on a long scroll. This is where it ended up, and what is still open.

Cost of one cover, measured on the Switch with the logs of this work:

| step | before | after |
| --- | --- | --- |
| card read of the small copy | not there | 5 to 16 ms |
| picture decode | 17 to 386 ms, on the draw thread | 1 to 2 ms, on a worker thread |
| cut to 2:3 and make small | 8 to 133 ms | 4 ms |
| send to the graphics chip | 16 to 30 ms for each cover, before the next draw | in a batch, with no wait |
| one row of seven covers | about half a second of stopped frames | no stopped frame; the pictures arrive as they are ready |

### Done

1. `src/media/cover_texture.{hpp,cpp}`: one worker thread reads, decodes and cuts each cover to 2:3 at 270x405, and the draw thread only makes the picture from the ready pixels. `MovieTile` asks for its texture each frame, because `MovieGridDataSource` has no hook for a row that scrolls in.
2. Decode with libjpeg at 1/2, 1/4 or 1/8 of the size (`scale_num` / `scale_denom`). This was the biggest win. stb is the fallback for files that are not JPEG.
3. Small copies on the card: `covers/small/<name>.jpg`, 270x405, JPEG quality 88, about 20 KB. `CoverCache` makes one with `covertexture::ensureSmall()` right after it saves a new cover. `decode()` reads the small copy when it is there, and writes it when it is missing, so a big cover is decoded once ever. Covers already on the card got theirs on their first look.
4. Upload batches (see section 21, item 5): all ready covers travel in one command list. `pump()` gathers them first: a batch leaves when three are ready, or after 120 ms for the first one.
5. The batch does not wait for the chip any more (section 21, item 6). Copies go on the drawing queue, so the next draw already sees them.
6. Picture limit 400, and read ahead: `MovieGridDataSource::cellForRow` calls `covertexture::prefetchRow()` for the rows just before and after. Prefetched covers wait behind the covers that are on screen, at most 28 of them.
7. A label only lays out its text again when the text changed. Row fill was 20 to 84 ms, partly text layout.
8. Held-button repeat is a setting now (section 21, item 5, `setRepeatTiming()`): the grid uses 700 ms, then one row each 260 ms. The genre list, the sort list and the player set the normal 250 / 100.
9. The decode thread is made with `new` and joined on the way out. libnx has no thread detach, so `detach()` throws; and without the join the thread used the static objects of `cover_texture.cpp` after they were destroyed, which broke the app on exit (Atmosphere `2001-0106`, user break). `main` calls `covertexture::shutdown()` after the main loop.

The timing logs of this work are removed again. What is left in the log: `cover: decode thread started` and `stopped`, `cover: cannot start the decode thread`, `cover: dropped old pictures, N held`, `cover: cannot make a small copy of ...`.

### If a scroll is still felt

1. Hold more covers. One picture is 270 x 405 x 4 = 427 KB. 400 covers is about 171 MB. The picture memory in borealis starts at 4 MB and adds a 4 MB block when it is full, so the limit is the memory of the app (a title override has about 3 GB). 600 covers is about 256 MB and cuts the drops on a long scroll; 800 is about 340 MB. Measured drops: 93 covers dropped in a 52 second scroll with a limit of 400.
2. Log the free memory once at the end of a scroll, so the limit is picked from a number and not a guess.
3. A second decode thread. The Switch has three cores and covers use one.
4. Covers that are still slow are the very large ones: a 2100 pixel wide poster took 148 ms at 1/4. Go to 1/8 for those.
5. Smaller covers (216 wide = 280 KB) would let more of them stay in memory, at a cost in sharpness.
6. `MovieTile::draw` calls `covertexture::pump()` for each tile. One call for each frame would be cleaner; it is cheap now, so this is tidying only.

## 20. YouTube playback (2026-12-12)

Status: built and confirmed on the console (build 09:29): a note plays with picture and sound.
The paragraphs keep the order of the work, because each one explains a rule in `media/curl_stream.cpp`.

A note that only links a YouTube page shows a "YouTube" badge and cannot play. Goal: it plays in our player, with sound and with the same overlay.

**Path A is built (2026-12-12, build at 02:18).** The player asks the player API on a worker thread, presses the one progressive file with video and sound (itag 18, 360p) into the curl stream, and the overlay says what it is doing. New files: `src/youtube/player_response.{hpp,cpp}` (pure parse, host tested) and `src/youtube/resolve.{hpp,cpp}` (curl). Changed: `core/movie.hpp` (`youtubeId` and `youtubeIdFromUrl()`, so an old cache entry with an embed URL still works), `core/movie_parser.cpp`, `core/library_cache.cpp` (`ytid`), `media/curl_stream.cpp` (user agent and referer for the stream, and the rate in the log), `media/mpv_player.cpp` (`startYouTube()`, `tick()`, `status()`), `ui/player_overlay.cpp`, `ui/movie_grid.cpp` (badge says "YouTube"), `activity/player_activity.cpp`, `tests/youtube_test.cpp`.

The path A questions are answered:
- The `ANDROID` 20.10.38 client answers `OK` and gives plain `url`s (no cipher) on 2026-12-12.
- Those URLs have no `n` parameter, so there is no speed limit on them. Measured from a home connection: 4.7 MB/s, far more than 720p needs. QuickJS and the `n` work are not needed.
- **Most videos have no progressive file any more.** Of the four notes tried on the device, none had itag 18; all four had only `adaptiveFormats` (picture and sound apart). So path A picks: a progressive file when there is one, else the largest AVC MP4 picture at or under the screen height (720 in the hand, 1080 in the dock) plus the best AAC sound, and mpv plays the sound through `audio-file`.
- AAC and AVC are chosen because the Switch hardware decoder and mpv handle them without surprises.
- **googlevideo answers 403 when the request carries no `Range` header.** A plain GET is refused with 403; the same GET with `Range: bytes=0-` answers 206 and sends data. Our curl stream only sent a range after a seek, so every YouTube stream failed with "Failed to recognize file format". `media/curl_stream.cpp` now always sends a range, from offset 0 too; other servers answer 206 to that as well. Measured on a home connection: 206 with the range, 403 without it, and with any user agent.

**Path A, second try (build 02:57).** The Android links turned out to be useless: they stop after about 2 MB. Measured from a home connection with a fresh link: `0-1000000` answers 206, `1000000-2000000` answers 206, `2000000-3000000` answers 403, and a jump to 50 MB answers 403 too. The same video from the `VISIONOS` client (1.02, needs `visitorData` from `/sw.js_data`) answers 206 at any offset (`50000000-`, `200000000-`), and its `Content-Range` gives the whole size. It sends about 2.7 MB per request and then closes the answer.

So the resolve now asks the visionOS client first and keeps Android as the fallback, and the stream sends a closed 2 MB range and asks for the next piece when one ends before the file does. Checked on the host: three 2 MB pieces of the 480p picture join into one MP4 that ffprobe reads as h264 644x480, 6870 s, and two pieces of the sound read as AAC.

The visionOS answer carries AVC video and AAC sound apart, so the picture and the sound still arrive as two files.

**Start delay, fixed 2026-12-12 (build 03:15).** The first two plays took 46 s to start and never started, because ffmpeg wants the index at the end of the fragmented MP4, and our stream answered every seek with a new download: 382 and 732 requests before the first frame. What we took from `murat303/ytb-player` (a fork of switch-newpipe):
- its stream refuses a seek past the downloaded part, so ffmpeg gives up on the index and plays at once;
- it keeps one connection for all pieces, because a TLS handshake per piece is slow on the Switch;
- it asks for 1 MB at a time.

`media/curl_stream.cpp` now:
1. keeps the downloaded bytes in a 32 MB memory window (16 MB is dropped at the front when it is full) and serves a read or a short seek back from it with no request at all;
2. answers `MPV_ERROR_UNSUPPORTED` to a seek outside that window, which is what stops the walk to the end;
3. keeps the curl handle between pieces, so the connection and its TLS session are reused;
4. asks for 1 MB per request;
5. logs the first three refused seeks and then every 64th, instead of hundreds of lines.

Nothing of the video is written to the SD card; only the log grows.

That try failed on the device (build 03:15): with every seek refused, mpv did not start. It read 16 KB, then asked for random far offsets (3.6 GB, 4.2 GB) hundreds of times, and no piece ever finished. So the rule from ytb-player does not carry over: their stream also lets a seek land anywhere in the file it has already written to the card, and their downloader keeps running on its own thread.

The fix (build 03:24) is the plain one:
- `size_fn` now answers with the real size from `Content-Range`, so mpv jumps straight to the end for the index instead of walking;
- a seek outside the memory window drops the buffer and asks the server for that place (one request, same kept connection), so any seek works;
- the stream waits for the first 64 KB right after it opens, so mpv finds the size and the start of the data at once;
- the 32 MB memory window, 1 MB pieces, one kept connection and the quieter log stay.

**Confirmed on the device 2026-12-12 (build 09:29):** two notes play with picture and sound. Device log 03:39: no `302` at all (140 pieces, all `206`), so nothing to redirect, and the seeks stayed inside the memory window: no request, no log line, and the picture moved at once.

Build 03:48 adds one repair: a server that closes a piece early (`Failure when receiving data from the peer`) no longer ends the stream. The bytes that arrived are kept and the rest of the piece is asked for again, up to six times.

Build 03:39 learns the machine behind the first `302 Found` and asks it directly for the later pieces, so the redirect is paid once per video instead of once per MB. If that learned address fails, the stream drops the part it sent and goes back to the address the player gave it.

Start was 10 s on the first note (3 s resolve, 2 s player setup, 3.5 s to the first bytes) and 1.4 s picture / 2.6 s sound on the second. Each 1 MB request first gets a `302 Found`, and curl follows it, so every piece pays one extra round trip.

That worked on the device at once: first frame after about one second, size and first piece logged. It played **without sound**: mpv listed only `Video --vid=1`, and the sound link was never opened. This mpv ignores the `audio-file` option. `murat303/ytb-player` adds the sound with the `audio-add <url> select` command after the file loads, and it is now done the same way in `pollEvents()` on `MPV_EVENT_FILE_LOADED` (build 03:29).

Below is the rest of the plan, still as written.

### What switch-newpipe does

Read from `mirusu400/switch-newpipe` (GPL-3; we take the facts, not the code):

- One endpoint does the work: `POST https://www.youtube.com/youtubei/v1/player?prettyPrint=false` with `{videoId, contentCheckOk, racyCheckOk, context:{client}}` and the client headers (`X-Youtube-Client-Name`, `X-Youtube-Client-Version`, a matching `User-Agent`).
- First it asks `https://www.youtube.com/sw.js_data` with a random `VISITOR_INFO1_LIVE` cookie to get `visitorData`. The Apple Vision Pro client needs it.
- Client chain, in order:
  1. `VISIONOS` 1.02 (Apple, `RealityDevice17,1`): gives `streamingData.hlsManifestUrl`. The master playlist lists 720p and 1080p variants and several audio groups (`EXT-X-MEDIA`), including YouTube's dubbed tracks and none marked default. 720p/1080p with sound, and no throttle. This is the path they use.
  2. `ANDROID` 20.10.38: gives `formats` (progressive, audio and video in one file, itag 18 is 360p) and `adaptiveFormats` (split tracks). This is the fallback.
  3. `ANDROID_VR` 1.65.10 (Quest 3): a last resort; the repo says YouTube now answers 403 after the first burst.
- HLS is the "no throttle" path. A progressive or adaptive `googlevideo.com` URL carries an `n` parameter; with a wrong or missing `n` YouTube limits the speed. NewPipe computes `n` with QuickJS and a function cut out of `player.js`.
- Their player writes the chosen HLS master to `sdmc:/switch/switch_newpipe_selected.m3u8` and gives that file to mpv, with `hls-bitrate`, `alang`, `referrer`, `user-agent` and `tls-verify=no`. ffmpeg then downloads the segments.
- Their build does not use the stock portlibs: `vendor/switch-portlibs` builds ffmpeg with mbedtls TLS and patches `mpv.pc` to link `-lmbedtls -lmbedx509 -lmbedcrypto`.

### What we have (checked in the devkita64 image)

- Stock `libavformat.a` has the `hls` demuxer and the `http` protocol, and the string `https`, but no TLS backend at all (no mbedtls, openssl or gnutls symbols). So ffmpeg cannot open an `https://` segment today.
- Our app already links mbedtls (it is used by `nostr/relay_client.cpp`), and `media/curl_stream.cpp` already plays an `https://` URL through libcurl: mpv reads it by a stream callback, and seek restarts the transfer at a byte offset. This is the code that plays our http video links now.
- Our `mpv` is averne's fork on the same portlibs ffmpeg, so it has the same TLS limit.

### Options

| option | what it gives | work | risk |
| --- | --- | --- | --- |
| A. Progressive 360p | plays now, audio and video in one file, seek works (range requests, as today) | small: a resolver and a few lines in the player | the `n` throttle can make 360p stutter |
| B. HLS through our own segment stream | 720p docked and 1080p, sound, no throttle | medium: a playlist parser and a segment stream | seek is limited to the part already fetched |
| C. ffmpeg rebuilt with mbedtls TLS | mpv opens the HLS URL itself, like newpipe | large: a second portlibs build in `build-mpv.sh` | the image and our build drift apart |
| D. `n` decryption with QuickJS | full speed on progressive and adaptive | large: a quickjs portlib and a JS harness | `player.js` changes often |

Plan: A first, then B. A is a day of work and it tells us from the device log how bad the `n` throttle really is. B is the feature people expect. C and D are only needed if B fails.

### Steps

1. `core/movie_parser.cpp`: keep the plain page URL (`https://www.youtube.com/watch?v=<id>`) instead of the `/embed/` URL, and add `Movie::youtubeId`. `core/library_cache.cpp`: save and load `ytid`; when it is missing and the URL is an embed URL, take the id out of the URL, so old cache entries keep working.
2. New `src/youtube/resolve.{hpp,cpp}`: libcurl calls in the style of `media/cover_cache.cpp`, `third_party/json` for the response. `visitorData()`, `player(client, id)`, `pickProgressive()`, `pickHls()`. The picking functions take a JSON string and return a small struct, so the host test can check them against saved responses.
3. `media/mpv_player.cpp`: a `start(ResolvedMedia)` path with `http-header-fields: Origin: https://www.youtube.com` and `referrer`, plus `user-agent`. Resolve on the player thread, not the draw thread, and put the state in the overlay (`YouTube: 720p HLS`, `YouTube: 360p`).
4. Path A: take itag 18 from `formats`, hand the URL to `httpstream::toPlayableUrl()` and play. Log the transfer rate at the end of a play, so the throttle is visible in numbers.
5. Path B: `media/hls_stream.cpp`. It reads the chosen variant playlist, keeps the segment list with durations, and serves the bytes as one stream to mpv through a second stream callback. Concatenated MPEG-TS segments play as one file. Seek jumps to the first segment at or before the target time, if that segment is already fetched.
6. `ui/movie_grid.cpp`: drop the "cannot play" dialog for YouTube. If the resolve fails, show the reason from `playabilityStatus`, then the dialog. The badge stays, but it means "plays through YouTube" and not "cannot play".
7. Docs and tests: `PLAN.md` gets the outcome; `tests/` gets fixture tests for the format and playlist pickers, and for the id from an old embed URL.

Order: 1, 2, 3, 4 (A), check on the device, then 5 and 6 (B).

### Risks

- YouTube changes the API, the client versions and the `player.js` function often. Keep every client name, version and `User-Agent` in one block at the top of `resolve.cpp`, and log `playabilityStatus` text on a failure.
- A bot check ("Sign in to confirm you're not a bot") can appear. The visionOS path needs no token today. If it stops working, C and D are the way back.
- Two extra requests for each play (visitor data, player API), about 200 to 500 ms. The overlay must show a load line, or the wait looks like a freeze.
- Age-restricted, private or region-locked video: `playabilityStatus` is not `OK`. Show the reason, keep the badge.
- Live streams and Shorts: live HLS has no end and a moving playlist. First make on-demand work, then look at live.
- Their code is GPL-3. Write our own; do not copy their files.

### Stream fixes after the review (2026-12-12)

The code review found two defects in `media/curl_stream.cpp` that no device run had reached.

1. **The window could grow.** When a learned address failed after a trim, `window.resize(windowAtRequest)` put empty bytes in the middle of the video. It now cuts back only, never grows.
2. **An empty piece could loop for ever.** A `206` answer with no bytes counted as success, so the stream asked for the same place again with no limit. An empty piece now costs a retry (`stream: empty piece at N, asking again (k)`), and after `kMaxRetries` the stream fails with `stream: empty piece at N after 6 tries, giving up`.

Two older sentences in this section are out of date. mpv plays the sound through `audio-add <url> select` after `MPV_EVENT_FILE_LOADED`, not through `audio-file` (this mpv ignores that option). And the 03:39 log showed no `302` on later pieces, because the address learned from the first redirect is reused.

Done since the review: the fixed ring block (`ByteRing` in `curl_stream.cpp`: 34 MiB, allocated once when the stream opens, a trim moves an index and copies nothing) in place of the growing vector, and the height limit on the progressive picker. Still open: a host test for the stream itself.

## 21. The copies of borealis (2026-12-12)

`switch/library/borealis` is a normal part of the tree, not a submodule we pull. If it is ever updated, these six changes must go back in. Items 1 to 4 are for the cover grid, 5 and 6 for the picture upload.

1. `library/lib/views/recycler.cpp`, `RecyclerFrame::selectRowAt()`: the selected row is put at the top edge. The old code scrolled it to the middle of the frame (`offset -= getHeight() / 2`), which showed only half a row below it. Now `offset -= cacheFramesData[count - 1].height`.
2. `library/include/borealis/views/scrolling_frame.hpp` and `library/lib/views/scrolling_frame.cpp`: new `ScrollAnchor` setting (`CENTER` or `TOP`; default `CENTER`) with `setScrollAnchor()`. `updateScrolling()` uses `localY` instead of the middle of the frame when the anchor is `TOP`. The recycler constructor sets `ScrollAnchor::TOP`. This is the part that really moves the row: `ScrollingFrame::updateScrolling()` runs on every focus change and `selectRowAt()` alone was not enough.
3. `library/lib/views/recycler.cpp`, `RecyclerFrame::getNextCellFocus()`: the frame only keeps the rows in view in memory, so UP from the top row had no cell to focus and borealis sent the focus to the header. Now, when the next row is not in memory, the frame scrolls it in with `selectRowAt()` and then focuses it. DOWN past the last loaded row uses the same path.
4. Same function: a row change keeps the same column. The old code used `getDefaultFocus()`, which is the first tile. The column logic must only run when the focus is on a *child* of the row (a grid tile); a list cell (the genre and sort lists use the same recycler) takes the focus itself, and picking one of its children left a view that cannot take focus, which froze those lists on the first item. Guard: `focus != currentView && focus->getParent() == currentView`.

5. `library/include/borealis/extern/nanovg/dk_renderer.hpp`, `library/lib/extern/nanovg/deko3d/dk_renderer.cpp` and `library/include/borealis/extern/nanovg/nanovg_dk.h`: new `DkRenderer::BeginUploadBatch()` / `EndUploadBatch()`, given to the app as `nvgBeginUploadBatchDk()` / `nvgEndUploadBatchDk()`. Before, every picture made its own command list and then waited for the graphics chip (`waitIdle`), which took 16 to 30 ms per picture. Inside a batch all the copies go into one command list. `src/media/cover_texture.cpp` uses it for the grid covers. `UploadBatch` (in `dk_renderer.cpp`) keeps the command memory and the scratch memory of the pixels alive until the chip is done with them.

6. Same three files: the batch does not wait. `EndUploadBatch()` submits the copies, signals a `DkFence` of the batch and returns; the copies are on the drawing queue, so every later draw already sees the finished pictures. `CollectUploadBatches()` (called once for each frame in `DkRenderer::Flush`) frees a batch once its fence says the chip is done, and waits for all of them if more than four are open. `DeleteTexture()` waits for open batches first, because a picture on its way to the chip must not lose its memory. `dk::Fence::wait(0)` is the non-blocking test; `waitTimeout` does not exist in this deko3d version.

Device check: the selected row stays at the top, UP and DOWN keep the column and stay in the grid, and the genre and sort lists move again.

### Patch for the shelf title (2026-12-12)

A moved-to row was only scrolled to the top of the window when the frame had to load it. Moving back up to a row still in memory left the scroll where it was, so the top shelf lost its title above the edge of the screen.

`switch/library/borealis/library/lib/views/recycler.cpp`, `RecyclerFrame::getNextCellFocus`: every up and down move now calls `selectRowAt()` for the target row, whether it was loaded or not, so that row always sits at the top of the window.

`borealis/` is in `.gitignore`, so the change lives in this repository as `switch/patches/borealis-recycler-row-scroll.patch`. `switch/build.sh` applies it before the build: it looks for the marker line in the file and skips the patch when it is there, so a fresh clone and a patched clone both build. The old block was:

```cpp
    long targetIndex = currentIndex + offset;
    View* targetCell = loadedCellAt(targetIndex);
    if (targetCell == nullptr && targetIndex >= 0
        && targetIndex < static_cast<long>(this->cacheIndexPathData.size()))
    {
        this->selectRowAt(this->cacheIndexPathData[static_cast<size_t>(targetIndex)], false);
        targetCell = loadedCellAt(targetIndex);
    }
```

## 22. Faults found and fixed, and the log

The log is the first place to look, and each fault below was found by a log line or by a screen that
said nothing. A fix is never complete until the reason is in the log and the screen says what went
wrong.

- Every run writes `sdmc:/switch/MovieArchive/moviearchive.log` (rotated to `.old` at 512 KB).
- The same lines go to stdout, so `nxlink -a <ip> -s MovieArchive.nro --args -d` shows them live.
- `--args -v` turns on the borealis debug view (FPS and log on screen).
- `std::set_terminate` writes `CRASH terminate: ...` before an uncaught exception kills the app. A hard fault (bad pointer, out of memory) writes no CRASH line, but the last lines still show the step it died in.
- Logged steps: startup, activity create/destroy, relay lines, library size, grid refresh (count and filter), every grid row built, every focus edge, every cover download result, a heartbeat every 5 s with the number of covers still queued.
- Each thread keeps a `step` name (`logStep`). The crash handler prints it: `CRASH terminate: <what> (step: <step>)`.
- Worker threads catch their own exceptions and log `worker: exception at step [...]`. A failed worker no longer kills the app.
- The heartbeat no longer uses its own thread (it uses `brls::delay`), to cut thread count.
- Relay connect and TLS failures log the mbedtls code and text, plus `errno`.
- The applet type is logged at start (3 = application / title override, 1 = applet).

### Exit and quit (2026-12-12)

- `setGlobalQuit(true)` is now set in `main()`, so the + button closes the app. Borealis leaves global quit off by default, so + did nothing before.
- Exit with + or with HOME both join the workers; the log shows `activity: library destroyed, worker joined` and no `CRASH` line.
- Device run at 18:37 confirmed: scroll past row 3 works, `cover: previous worker joined` appears, social pass ends at `social: 445 movies have interactions`, exit is clean.

### Scroll crash root cause (2026-12-12)

`CRASH terminate: no active exception (step: cover: worker start)`, right after `grid: cell for row 3`, with `cover: worker started` in the log twice. The cover worker returned when the queue ran empty, but its `std::thread` stayed joinable. The next `worker_ = std::thread(...)` overwrote a joinable thread, and `std::terminate` ran. Row 3 was just the first scroll after the queue emptied. Fix: `startWorker()` joins the finished worker before it starts a new one; `running_`/`starting_` are set inside `startWorker()` under the same scheme.

### Crashes found and fixed (2026-12-11/12)

1. `thread_local` in the logger killed the app before `main()`, so no log appeared. Fixed: a plain global holds the step name.
2. Exit crash: `CRASH terminate: Function not implemented (step: relay: tcp connect)` came 17 ms after `activity: library destroyed`. The relay worker kept fetching social stats after the screen was gone, and the app shut its sockets down under it. Fixed: `FetchOptions::isCancelled` is checked between relays, pages and batches; the activity joins its worker (up to 1.5 s) before it lets go; `CoverCache::stop()` joins its worker too.
3. Exit crash proof: the log shows `activity: library destroyed, worker detached` 17 ms before the crash, so the fetch worker was still alive at shutdown.
4. Build with `thread_local` also showed the app could reach `main` but the first line was lost, so the logger now prints to stdout before it opens the file and logs `fopen` errors with `errno`.

### Crash seen on device (2026-12-11)

`CRASH terminate: Function not implemented` right after `library activity pushed`, and every relay fails with `cannot open TCP connection`. `Function not implemented` is ENOSYS, which a C++ std call throws as `std::system_error` (thread, mutex or file system). Build 2026-12-11 17:52 removed the extra thread and adds step names, so the next log names the exact call.

### Focus and the shelf title (2026-12-12, second round)

Two faults came from the scrolling frame, not from the shelves:

1. **The title of the focused shelf stayed above the screen.** `ScrollingFrame::updateScrolling` centred the *small view* with the focus, which on Home is a cover, not the shelf. The cover is 174 tall inside a shelf of 232, so centring the cover pushed the 28 points of title above the top edge. The frame now climbs from the focused view up to the row that is a direct child of its content view, and scrolls to that. On Home that row is the whole shelf, so the title stays in view; on All Movies it is the same row as before.
   `switch/patches/borealis-scrolling-frame-focus-row.patch`.
2. **No focus at start.** The first focus was asked for as soon as the data arrived, but a `RecyclerFrame` builds its cells in its first layout, one frame later. The focus request had nothing to land on, and the only focusable view left was the screen box under it, which draws no highlight. `focusFirstCover()` in `library_activity.cpp` asks again for the next four frames, and logs `activity: focus on the shelves, attempt N`.

### Focus keeps its place (2026-12-12)

Coming back from a detail screen reloaded the covers, and `reloadData()` puts the scroll back to the top and the focus on the first cover. So `A` then `B` always landed on the first shelf.

`ui/movie_grid.hpp` now has `TileRowCell`, the base of both the grid row and the home shelf: it can say which cover holds the focus and put the focus back on one. Before a refresh reloads the cells, `library_activity.cpp` takes the row and the cover of the focused view; after the reload it scrolls that row in and focuses that cover. The place is only taken when the focus is inside that frame, because the other screen's rows are also `TileRowCell`s and their row numbers mean nothing there.

### One any-input check (2026-12-12)

`ui/input.hpp` holds `anyControllerInput()` and `kStickMoved` (0.35). The home hints and the player popup both call it, so a button the screen has no action for counts as input in both places, and the stick threshold lives in one line.

## 23. Risks

1. **mpv inside borealis.** Settled (section 10): mpv draws straight into the framebuffer that borealis presents, and the UI draws on top. A focused borealis view paints its own highlight over itself, so a full screen view needs `setHideHighlight(true)`. Keep that in mind for every new full screen view.
2. **Our mpv is our own build.** Stock `switch-libmpv` has no deko3d output and no audio. The build comes from averne's fork through `switch/build-mpv.sh`, which needs meson, waf and the devkitPro ports (decision D3). A portlibs update can break it.
3. **`switch-curl` is 7.69** (no WebSocket support), hence the own mbedtls + wslay client.
4. **secp256k1 on devkitA64** may need `-DSECP256K1_DISABLE_ASM=ON`. Only needed for D1 option 2/3.
5. **The device tests are yours.** I can build the `.nro` and run the host tests here, not the app on your console. A check is: copy the file over FTP (section 3), then read the log or look at the screen. Ask me for a checklist when a change needs one.
6. **archive.org** throttles (429) and some items are dark (403). Handled in M3 with the `is_dark` check and a descriptive User-Agent.
7. **RAM.** Switch homebrew gets a small heap by default. Borealis plus mpv plus JSON caches needs a raised heap size in the NPDM/`__nx_heap_size`. Checked in M0.
