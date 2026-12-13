# Nostr relays and curators: plan (2026-12-13)

Goal: the relays and the curators live on the Settings screen, not in the code. Each curator's own
outbox relays (NIP-65) join the check, so a note on a curator's home relay is found. A relay that does
not answer is skipped for a while, and it is never skipped for ever.

This file holds the plan. `PLAN.md` stays the index: section 18 is the Settings screen, section 2 is
the order of work.

## 1. What the web version does

Read from `movie-archive/src/services/nostr.ts` (line numbers of the copy in this tree).

- **Seeds.** `RELAYS` (line 15) is five relays: `relay.damus.io`, `relay.primal.net`, `nos.lol`,
  `nostr.mom`, `nostr.land`. `DEFAULT_NPUBS` (line 24) is four curators.
- **Phase 1, discovery** (line 197): one fetch from the seeds for kinds `[0, 10002]` of every curator.
  A kind `0` gives the name. A kind `10002` is the curator's relay list (NIP-65).
- **Outbox rule** (line 209): keep a tag `["r", url]` when it has no third part **or** the third part
  is `write`. Drop the trailing `/`, keep only `wss://`, and drop `nostr.band`. Save the list per
  pubkey in `localStorage` under `movie_archive_relay_cache`, and probe each relay.
- **Phase 2** (line 237) fetches the notes from the seeds **and** the curator relays.
- **Relay health** (line 54): `relayHealth` holds `{failures, lastAttempt}` per relay. Three failures
  and the relay is out. Backoff after each try: 30 s, then 5 min, then 30 min. One success deletes the
  record. `getHealthyRelays()` filters the list before every fetch, and `probeRelay()` tries a relay
  alone on boot.
- **Publish** (line 487) reads kind `10002` again for the `read` markers. We are read-only (decision
  D1 in `PLAN.md`), so we do not need that part.
- **Metadata relays: this copy of the web app has none.** Every `wss://` in `movie-archive/src` is one
  of the five seeds, and phase 1 asks those five for kinds `[0, 10002]`. That works only while a curator
  happens to be on a seed. The clients that do it well keep a small set of relays that hold metadata
  and not notes; the `koteitan/nostr-research` table names `wss://purplepag.es`,
  `wss://directory.yabu.me`, `wss://indexer.coracle.social` and `wss://user.kindpag.es` for kinds
  `0`, `3` and `10002`. Our port takes `wss://purplepag.es`, `wss://directory.yabu.me` and
  `wss://indexer.coracle.social`, in their own list in `config.json`, and asks them for kinds `0` and
  `10002` and never for `1`. They are defaults only: the Settings screen has no rows for them, and the
  list is there so that a person can still change it on the card.

## 2. What our app does now

- Relays and curators are compiled in: `nostr/defaults.cpp` holds the same five relays and four npubs,
  and `library_activity.cpp` `runWorker()` turns the npubs into hex keys there. No screen changes them.
  `nostr/defaults.hpp` says "same as the TypeScript app", and the two have not parted yet.
- There is no config file. The files on the card are `library.json`, `state.json`, `covers/`,
  `moviearchive.log` and `boot.txt` (`PLAN.md` section 1).
- Kind `10002` is read **nowhere** (`10002` does not appear in `switch/src`), so a note that only sits
  on a curator's own relay is invisible today.
- A fetch walks the relay list one relay at a time (`nostr_service.cpp`, `fetchNotes` and
  `fetchByFilter`). A relay that is down costs a wait inside `mbedtls_net_connect`
  (`relay_client.cpp` line 180), which has **no timeout**; only reads have `mbedtls_ssl_conf_read_timeout`
  (`ioTimeoutMs`, 500 ms from `runWorker`). With five relays that is a few seconds; with fifteen it is
  a minute.
- `relaysAnswered` counts the relays that connected, and `runWorker()` already puts "The relays did not
  answer" in the red box when the count is 0. A relay that fails while another answers says nothing.

## 3. The config file

New `core/config.{hpp,cpp}`, host tested, written through `safewrite::writeText()` so a cut write keeps
the old file (`PLAN.md` section 15). Path `sdmc:/switch/MovieArchive/config.json`.

```json
{
  "v": 1,
  "relays": [ { "url": "wss://relay.damus.io", "on": true } ],
  "curators": [ { "npub": "npub1...", "on": true, "name": "KinoStr" } ],
  "outbox": [ { "pubkey": "<hex>", "relays": [ "wss://..." ], "savedAt": 1765670400 } ]
}
```

- A missing file gives `defaultRelays()` and `defaultNpubs()`, and they are written to the card at
  once, so there is a file to edit from the first start.
- A broken file gives the defaults too, but it is **left as it is**: a person may be in the middle of an
  edit over FTP, and the log says what was wrong with it.
- A file whose relay list is empty is refused the same way, because an empty list would look like the
  network is down. A list where every entry is off is a choice and is kept: the worker then shows the
  card library and says "No relay is on" in the red box.
- The screen will refuse to save a list with nothing on, so a viewer cannot shut the network off by
  accident (milestone 2).
- `name` is the curator's kind `0` name, filled the first time the profile is seen. It saves a JSON
  parse on the Settings screen and gives the row a title.
- The outbox cache goes here and not in a third file. It is refreshed when it is older than 7 days or
  when the curator list changes.
- Relay health does **not** go on the card. It lives in memory for the run (`core/relay_health`), so a
  failing relay costs no card write, and a new start gives it one more try.

## 4. The Settings screen

The screen exists (`activity/settings_activity.{hpp,cpp}`, `PLAN.md` section 18) and the relay rows
are on it. Two lists and the build stamp under them do not fit one screen, and the relay rows already
fill it, so the screen becomes tabbed.

### The tabs

`brls::TabFrame`: a sidebar on the left with the three tab names, one list on the right. Only the open
tab is in memory, so the two lists never draw at once.

1. **General.** Read-only lines, and the two actions that touch a whole list:
   - the version, the build date and time, and the card folder;
   - `Curators: 4, 4 on` and `Relays: 5, 4 on`;
   - `Read the lists from the card` — this is the `RB` of the relay screen today, and it is how a list
     edited over FTP gets in without a restart;
   - `Reset the lists to the defaults` — asks first, and touches both lists.
2. **Curators.** One row per curator: the name (or the first 12 and the last 6 characters of the npub),
   the npub in small grey text, and `On` or `Off`.
3. **Relays.** One row per relay: the url, `On` or `Off`, and later a `home` mark for a relay that came
   from a curator's own list rather than from our list.

`LB` and `RB` move between the tabs from anywhere on the screen, and `LEFT` from a row reaches the sidebar, which is the borealis way. The screen opens on Gecancel that last request. neral, the first tab.

The sidebar is narrow: the theme gives a `brls::TabFrame` 410 points, and three words do not need a
third of the screen, so the screen sets `brls/tab_frame/sidebar_width` to 170 before it makes the
frame. The frame reads that metric when it inflates, so the order matters.

### The keys

- `A` turns the focused row on or off, or runs the action of a General row. An entry that is off stays
  in the file, so it is easy to bring back.
- `X` removes the focused row, after a `brls::Dialog` question.
- `Y` adds an entry by text (`brls::EditTextDialog`), with a check. An npub must be 63 characters and
  must decode (`npubToHex()`), a relay must start with `wss://` and must not already be in the list. A
  bad entry says why and keeps the box open. This waits for the keyboard (milestone 6).
- `B` goes back. A change saves `config.json` at once, and a failed save puts `Kind::Config` in the red
  box of Home, which is what the relay rows do today.

Two rules from `PLAN.md` hold here as well: the screen must not take the focus from a list it does not
own, and every failure says so on the screen, not only in the log.

**Typing is the weak point.** An npub is 63 characters. `brls::EditTextDialog` exists in our borealis
copy, but how it takes keys on the Switch is not proven here: there is no `KeyboardView` in
`library/include/borealis/views/`, and libnx `swkbd` has to be checked in title-override mode. So the
usual way in must not be typing:

- the card file is the main door: `config.json` is plain JSON, and a person can edit it over FTP;
- the Settings screen gets `Reload the lists from the card` (a `brls::Dialog` row), which reads the
  file again without a restart;
- typing is built last, after one small test on the console (`swkbdShow` in this app).

## 5. Outbox relays (NIP-65, the `write` markers)

One new step before the library fetch, in `runWorker()`:

1. Build the enabled curator keys from the config (not from `defaultNpubs()`).
2. Ask the **metadata relays first, then our relays** for kind `10002` of those keys, with
   `fetchNotes(pubkeys, {10002}, 0, options)`. The metadata relays (`wss://purplepag.es`,
   `wss://directory.yabu.me`, `wss://indexer.coracle.social` by default) keep a relay list even when the curator never wrote a note on
   a seed, which is the case the five seeds miss. The same list is asked for kind `0` before the notes
   are fetched, and those profiles go into the library.
3. Pick each curator's relays with the web rule: tag `["r", url]` with no third part or `write`, strip
   the trailing `/`, keep `wss://` only, drop `nostr.band`, drop a relay we already have.
4. Save the result in `config.json` under `outbox` with `savedAt`, and use it while it is under 7 days
   old, so a normal start opens no extra connection.
5. The check list is the enabled relays first, then the outbox relays, capped at **12** in total. The
   cap keeps the serial walk inside a few seconds. The log says what was dropped: `relays: 4 ours, 5
   from curators, 3 over the cap left out`.
6. Pass the list in `FetchOptions::relays` to `fetchLibrary()` and `fetchSocialStats()`. Nothing in
   `nostr_service` changes for this: empty means the defaults today, so the defaults move to the config
   and the service keeps its rule.
7. A curator with no `10002` gets one log line and the seeds only. A relay list that arrives empty is
   not cached, so the next start tries again.
8. The `offline` file stops all of this as it stops the rest of the network work.

`library.json` keeps what the old relays gave us. `merge()` never drops a note, so turning a relay off
does not empty the shelves; a note leaves only when it is unseen for a full refresh's worth of time,
which is a separate question (open, section 9).

## 6. Unresponsive relays

Two parts: a timeout, and a memory of failures.

**The timeout. DONE.** `mbedtls_net_connect` has none. `RelayOptions` gets `connectTimeoutMs` (4000),
and `connectWithTimeout()` in `relay_client.cpp` sets the socket non-blocking for the connect, waits
with `select` until the limit, and asks `getsockopt(SO_ERROR)` for the reason. A dead host costs 4 s and
no more. The log says `relay: connect timeout after 4000 ms host=…`, and the relay counts as a failure.

**The memory. DONE.** `core/relay_health.{hpp,cpp}`, one table for the app (`relayhealth::shared()`),
with a mutex so the worker and the Settings screen can both touch it. The clock is passed in, so the
host test drives it with fixed numbers:

- `bool healthy(const std::string& url, int64_t nowMs)`
- `void failed(const std::string& url, int64_t nowMs)`
- `void ok(const std::string& url)`
- `std::string status(url, nowMs)`: empty, or `skipped for 4 min`.
- `int skippedCount(nowMs)`
- Same numbers as the web app, so behaviour does not surprise anyone who knows it: one failure costs
  30 s, a second 5 min, and from the third on the relay is out for 30 min; one success clears the row.
- It is not written to the card. A new start gives every relay one more try.
- The service skips a relay in `fetchNotes()` and `fetchByFilter()` before it opens a socket, and
  records `ok()` or `failed()` after the try. A relay that is skipped is not counted in
  `relaysAnswered`, so a refresh where only dead relays were skipped still counts as answered.

**What the viewer sees.**

- The line above the relay rows counts them: `1 relay did not answer and is skipped for a while.`
- A skipped relay's row carries a second line: `skipped for 4 min`. The On/Off value stays.
- A relay that fails while another answers does **not** raise the red box: the refresh worked. The
  skipped relay is a line in the log and a mark in Settings.
- The red box stays for "no relay answered" (`notice::Kind::Refresh`), as today.
- The social pass walks the same list, so a dead relay is not paid for 12 times. That is the main gain
  on a slow start.

## 7. Milestones

Each one builds and can be checked on the console alone. One commit each.

1. **`core/config`. DONE (2026-12-13).** `core/config.{hpp,cpp}` loads, saves and defaults the two
   lists, `config.json` goes through `safewrite::writeText()`, and `runWorker()` takes its relays and
   keys from it. A missing file is written with the defaults; a broken one is left alone. Two guards
   keep the service from falling back to the compiled list: no relay on, or no curator on, shows the
   card library and says so in the red box. `tests/config_test.cpp` covers a good, a broken and a
   missing file, a hand-written file with duplicates, another version, and a file with no relay. Log
   line: `config: loaded 5 relays (5 on), 4 curators (4 on), 0 outbox lists`. The card check, once the
   `.nro` runs: `config.json` appears under `sdmc:/switch/MovieArchive/`, and the log names what it
   loaded.
2b. **The tabs. DONE (2026-12-13).** `brls::TabFrame` with General, Curators and Relays; the relay
   rows are on Relays; the counts and the two whole-list actions are on General; `LB` and `RB` move the
   tab and land the focus on a row; the screen opens on General, and the sidebar is 170 points wide. The Curators tab
   holds one line until milestone 3. A row has no `B` of its own any more: `brls::TabFrame` gives the
   sidebar the focus on the first press, and the next press leaves the screen. The card check: `LB`
   and `RB` move the tab, `A` still turns a relay on and off, and `General` shows the two counts and
   the build stamp.

2. **The relay list on Settings. DONE (2026-12-13).** One row for each relay on
   `brls::ScrollingFrame`, with `On` or `Off` and the count beside the title. `A` turns a relay on or
   off, `X` removes it after a question, `LB` puts the five defaults back after a question, `RB` reads
   `config.json` again (no keyboard needed for an edit over FTP), and `B` goes back. Each change is
   written at once; a failed write says so on the screen and in the red box (`Kind::Config`). The
   remove runs from the dialog, so the row that answered `X` is never deleted inside its own handler.
   The worker reads the file at the next start, and the screen says so. The card check: start once,
   then turn a relay off and look at `config.json` over FTP and at the log line on the next start.
3. **The curator list on Settings. DONE (2026-12-13).** The Curators tab holds one row for each
   curator: `A` on or off, `X` removes it after a question, like a relay row. The row shows the kind 0
   name with the start of the npub in small grey text under it (`npub1tn2lsp...chmc3`), and the npub
   alone when the library has no profile for it. The names come from the profiles of the library that
   is in memory, which `LibraryActivity::openSettings()` hands to the screen, so no parse of the
   library file happens; a name that is found is written into the curator entry, so the next save keeps
   it. The count on General is built when that tab opens, so it is always current. The card check: a
   name on the Curators tab, `A` turning a curator off, and `Curators  4, 3 on` on General.
4. **Outbox. DONE (2026-12-13).** Before the library fetch, `runWorker()` looks for a cached list for
   every enabled curator; when one is missing or older than seven days it asks the enabled relays for
   kind `10002` of all of them in one request. The newest event for each curator goes through
   `outbox::writeRelays()` (`core/outbox.{hpp,cpp}`, host tested) and is kept in `config.json` with its
   time. A list with no write relay is not cached, so the next start asks again. The check list is
   `outbox::merge()`: our relays first, the curators' after, no doubles, 12 in all; our own list is
   never cut. `FetchOptions::relays` carries the result into the library fetch and the social pass. Log
   lines: `outbox: asking for the relay lists of 4 curators`, `outbox: 3 of 4 curators have a relay
   list`, `outbox: 4 cached lists are young enough`, `outbox: <hex> has no relay list`, `relays: 5
   ours, 4 from curators, 1 over the cap left out`, `relays: 9 in the check`. `tests/outbox_test.cpp`
   checks the marker rules, the slash, `ws://`, `nostr.band`, doubles, the cap and a viewer's own long
   list. The card check: the outbox lines in the log on a start, `outbox` entries in `config.json`, and
   a note that only sits on a curator's own relay in the library after the step. The kind `10002` and
   kind `0` requests go to the metadata relays of the config (`wss://purplepag.es`,
   `wss://directory.yabu.me`, `wss://indexer.coracle.social` by default) before our own, because a profile or a relay list often lives
   only there; `profiles: 3 of 4 curators have one` is the log line for the kind 0 pass.
5. **Unresponsive relays. DONE (2026-12-13).** `connectTimeoutMs` (4000) with a non-blocking connect,
   `core/relay_health` with `tests/relay_health_test.cpp`, the skip in both fetch paths, the skipped
   count above the relay rows and a `skipped for 4 min` line on the row. `FetchOptions::health` is the
   hand-over, so a caller without one keeps the old behaviour and the host tests stay simple. Log
   line: `relays: 9 in the check, 1 in a wait from an earlier try`. The card check: take the console
   off the network and start; the refresh should cost about 4 s per dead relay once, then the log
   says `skipped, it did not answer before` and the Relays tab shows the count.
6. **Typing an entry** (`EditTextDialog` or a letter grid), only after the software keyboard works in
   this app. `Reload the lists from the card` comes with milestone 2 instead, because it needs no
   keyboard.
7. **Docs**: `PLAN.md` section 18 and the milestones, and this file, updated with what the device showed.

## 7b. Where to go from here

Found on the console on 2026-12-13, in the order the work should take:

1. **The focus at open.** The relay rows did not take the focus when the screen opened; the first press
   of `RB` gave it. The frame that holds the rows sets its content in its first layout, one frame after
   the screen asks, so the screen now asks again for up to five frames, as the Home shelves do. Fixed
   with milestone 2; the console check is a fresh open with no button pressed.
2. **The tabs (2b).** Done: the screen is tabbed, so the curator rows have a place of their own.
3. **The curator rows (3).** Done: the same pattern as the relay rows, with the kind 0 name over the
   npub.
4. **The outbox step (4).** The first milestone that changes what the app fetches, and the one that
   finds notes the five seeds never had.
5. **The relay health (5),** then typing (6).

## 7c. After the code review (2026-12-13)

Five differences from the web app, all in one build:

1. **The newest profile wins.** `nostr::Profile` keeps the raw kind 0 content and its
   `created_at`, and `rememberProfile()` keeps the newer copy. Before this, the events
   arrive newest first and the last write was the oldest copy, so a slow relay could
   put an old name back.
2. **A fresh socket for every request.** The kept-socket pool was tried, measured on the
   card and taken out again (see the paragraph below the list). `fetchByFilter()` opens
   one socket per relay, asks all of them at once, and closes them at the end of the
   call, so a relay's silence never outlives the request.
3. **The social pass is back to the shape of `edb9e3d`.** `fetchByFilter()` asks one
   relay at a time, each on a fresh socket that is opened for its turn and closed
   before the next relay starts: REQ with sub id `q`, 50 ids, read with `poll(100)`
   until EOSE or 4 s of silence, then CLOSE. No linger, no request limit. That build
   found 183, 200 and 222 interactions per batch and 483 movies with interactions on
   every run. The parallel rewrite in `e450183` (six sockets at once, 25 ids, 15 s of
   silence, a 25 s request limit, a 1 s linger) came back with 0 on the console, and
   no single cause was proven: the same request from this computer still gets events.
   So the shape that worked goes back first, and any change after it is one at a time,
   with the log read before the next one.
   The first change on top of it: `fetchSocialStats()` keeps one socket per relay for
   the whole pass instead of one per batch — the same relay was asked 11 times, so 11
   TLS handshakes became 1. The pass ran 21 s to 124 s with about 9 s per batch, and
   most of that was handshakes (`nostr.mom` alone took 2 to 3 s a batch). Everything
   else stays: one relay at a time, sub id `q`, 50 ids, `poll(100)`, 4 s, no linger,
   no request limit. A dead socket is dropped and its relay is marked by the health
   rule; the kept sockets are closed when the pass ends.
   What the log must show after this change: the same 183, 200, 222 and 483 numbers,
   and a pass that ends in about 20 s. A count of 0 means the kept socket is the
   problem, and the build before it (`89350bc`) is the one to go back to.
4. **The handshake sends `Origin: https://moviearchive.local`.** A test from the
   computer with and without it: `nos.lol` answered `101` both ways, and
   `relay.damus.io` and `relay.primal.net` answered a normal `200` page both ways. So
   the header does not explain the three refusals on the console, and the next thing
   to look at is the relay's own limit for the console's address.
5. **A metadata relay that the file does not name is added** from the defaults when
   the file is loaded, so a `config.json` from a build with two metadata relays gets
   the third one without a hand edit.

Also: `until` steps back one second when a full page shares one timestamp, like the
web app, instead of stopping.

**The pool was measured on the card and taken out (2026-12-13).** With kept sockets the
social pass came back with 0 interactions for all 530 films, the note pass took 87 s
instead of 21 s, and each pass started with a 30 s stall. The relays hang up after one
subscription: `damus`, `nos.lol`, `nostr.mom` and `nostr.land` answered the profile
request and then stayed silent for the full 8 s limit, and the close of a socket they
had hung up on blocked about 30 s. Three faults were fixed on the way and stay fixed:
end of file is a dead socket (it was "would block"), every poll flushes wslay's send
queue, and every REQ has its own subscription id.

6. **A metadata relay is never asked for a note or an interaction.**
   `outbox::metadataOnly()` knows `purplepag.es`, `directory.yabu.me`,
   `indexer.coracle.social` and `user.kindpag.es`, and `runWorker()` drops them from our
   own list and from every curator outbox, with a log line. One curator names
   `purplepag.es` in their own list, and it was asked for kind 1 notes (8 s, 0 notes)
   and for interactions in every batch.

## 8. Tests (host)

- `tests/config_test.cpp`: round trip, a broken file (falls back to defaults), a missing file, an
  unknown field kept or dropped, an `npub` that does not decode, a relay that is not `wss://`, and a
  save that leaves the old file in place when the write fails.
- `tests/relay_health_test.cpp`: two failures still healthy, three failures out, the wait of 30 s, then
  5 min, then 30 min, a success clears the row, a second relay does not touch the first.
- `tests/outbox_test.cpp`: a `10002` content with `["r", url]`, `["r", url, "write"]`,
  `["r", url, "read"]`, a trailing `/`, a `ws://` url, a `nostr.band` url, and an empty list. The
  picker is a pure function in `core/` so the test needs no network.
- `tests/run_tests.sh` lists the new sources by hand (CMake globs, the test script does not).

## 9. Risks and open questions

1. **Typing on the console.** `swkbd` in title-override mode is unproven here. Until it works, a new
   curator or relay comes from the card file. That is why the card reload comes first.
2. **More relays, more time.** The walk is serial. The cap of 12 keeps a start near 5 s when the
   relays answer. Parallel connections would be the real fix; it needs one thread per relay and the
   `relay_client` is blocking on purpose.
3. **A relay that answers but lies.** A relay that connects and sends nothing is not a failure today;
   `pageIdleTimeoutMs` (8 s) ends it. It gets no failure mark, so it is paid for again at the social
   pass. Consider counting an idle timeout as a failure (open).
4. **Notes from a relay that leaves the list.** `library.json` keeps them, so the shelves do not empty.
   The other side is that nothing removes a note that no relay has any more. A "clear the cache" row
   is still open in M4.
5. **Two curators on one relay, one curator on none.** The union solves the first; the log line solves
   the second, but the viewer sees nothing on the screen. Consider a small "curator has no relay list"
   note in Settings (open).
6. **The defaults drift.** `nostr/defaults.cpp` says it copies the TypeScript app. Once the config file
   exists, the defaults are only a first start. Keep them in one place and say in the file that they
   are a copy (open).

## 10. Info: what we learned about nostr requests (2026-12-13)

Six hours went into the social pass because we changed many things at once and guessed instead of
reading. This section keeps the facts, so the next person does not pay for them again.

### The shape of a request

1. **One socket per relay. Many subscriptions on it.** This is what every client does and what the
   developer guide says: open one connection per relay and run all your subscriptions over it. A new
   TLS handshake per ask is slow (2 to 3 s each on this console) and it is hammering the relay.
2. **A `REQ` may hold several filters.** NIP-01 joins them with OR:
   `["REQ","q7",{...},{...},{...}]`. This is the way to ask for many lists of ids in one go, and it is
   the reason the social pass works today: 8 filters of 50 ids per `REQ`, two `REQ`s per relay for
   530 ids.
3. **Never send `CLOSE` and then a new `REQ` on the same socket.** That was the whole fault. The
   relays hung up inside 250 ms of the next ask: `relay connection lost` on six sockets at once. With
   the closes moved to the end of the relay's turn, both requests are served on one socket and no
   relay hangs up. The spec does define `CLOSE`, and relay handling of it is not the same everywhere;
   the safe rule is to ask everything you need, then close.
4. **Give every `REQ` its own subscription id** (`q1`, `q2`, ...). Relays keep subscriptions apart by
   that string, and reusing one that has been closed is at best unclear.
5. **An empty list matches nothing.** NIP-01: if a filter list is empty, no event can satisfy it, so
   the relay answers `EOSE` at once with no events. An instant empty answer is a sign of an empty or
   rejected filter, not of a slow relay. Clients should never send an empty list.
6. **Keep `#e` lists at 50 values.** Some relays refuse a filter with more than 64 values, and nostream
   counts all values of a filter together (2500 by default). 50 is inside every limit we met.
7. **`limit`, `max_limit` and `default_limit`.** A relay clamps a larger `limit` silently, and some
   send a `default_limit` page if you send none. With `#e` lists we leave `limit` out: every match
   comes back, newest first.
8. **A relay may answer `EOSE` with nothing and mean it.** `nostr.snort.social` returns 0 events for
   every social request and 0 notes for kind 1. That is an answer, not a failure, and it must not
   mark the relay dead.

### The relay limits we measured (NIP-11, 2026-12-13)

| relay | software | `max_subscriptions` | `max_limit` | `max_message_length` | auth |
| --- | --- | --- | --- | --- | --- |
| nos.lol | strfry | 200 | 500 | 131 072 | no |
| nostr.mom | strfry | 200 | 500 | 131 072 | no |
| nostr.land | NFDB | 200 | - | 65 535 | no |
| relay.ditto.pub | Ditto | 20 | 1000 | 4 000 000 | no |
| relay.snort.social | memlay | 300 | 5000 | 524 288 | no |
| spatia-arcana.com | pyramid | 1001 | 500 | 100 000 | no |

None of them limits us to one subscription, and none asks for auth. A kept socket with two requests
is far inside every published limit.

### The wslay rules (the library under our WebSocket)

1. **The receive callback returns -1 and names the reason.**
   `wslay_event_set_error(ctx, WSLAY_ERR_WOULDBLOCK)` for "no data yet",
   `WSLAY_ERR_CALLBACK_FAILURE` for end of file or a broken socket. Returning the code itself is
   wrong: wslay reads it as a fatal failure, turns reading off for that socket for good, and the
   socket goes deaf. This was our bug, and it only showed on a kept socket, because a fresh socket is
   never read twice.
2. **After a fatal error, do not call `wslay_event_recv()` again.** Close the socket. `poll()` sets
   `wsBroken` and the owner drops the socket.
3. **Flush on every poll.** A queued frame is a message the relay never sees.
4. **End of file is a dead socket, not "would block".** Saying "would block" hides a dead socket for
   ever, which a kept socket makes worse. `lastError()` says "relay connection lost".

### Numbers from the console (2026-12-13)

| build | shape | time | interactions | movies |
| --- | --- | --- | --- | --- |
| `89350bc` | fresh socket per ask, 50 ids, 11 batches | 102 s | 2013 | 483 |
| `8666303` | kept socket, 8 filters per `REQ`, 2 `REQ`s per relay | 17.7 s | 2195 | 483 |

The count of movies with interactions is the same: 483. The social pass is six times faster, and the
relays are asked twice instead of eleven times.

### How to work on this code

1. Keep the known-good build. Put its commit and card sha256 in the message and go back to it when a
   change fails. `89350bc` and today's `8666303` both give 483 movies.
2. One change at a time, then read the log. Eight changes in one commit cost the whole day: no result
   could be attributed to anything.
3. Read the library and spec pages before the first theory, not after the third. The wslay manual had
   the answer on its first page.
4. Every failure must say why in the log. A silent `0 replies` looked like an empty answer for hours;
   one line, `relay connection lost`, found the cause.
5. Say "new build on the console, please test it" in the same message as the upload. A test the user
   cannot see is a test that never happens.
6. Before a theory about the console, read NIP-11 of the relay: `curl -H "Accept: application/nostr+json" https://relay/`. The limits are published.
