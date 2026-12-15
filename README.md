# Movie Archive

A film library that reads its data from nostr relays.

- `switch/` holds the Nintendo Switch homebrew app. It shows the films, their
  details, notes, likes and zaps. It plays a film with mpv and its YouTube notes
  too. The screens use borealis and deko3d.
- `movie-archive/` holds the original web app (React + Vite). The Switch app is
  a port of it.

## Folders

| path | what is in it |
|---|---|
| `switch/src/` | the app: screens, nostr client, player, cache |
| `switch/tests/` | host tests for the logic that does not need a Switch |
| `switch/resources/` | icon, fonts, hint icons, CA certs |
| `switch/patches/` | small patches the build applies to borealis |
| `PLAN.md` | the state of the port and why the code is the way it is |
| `nostr.md` | the nostr and relay plan, with what we measured |

## Build the Switch app

The build runs in the official devkitPro container. It needs podman or docker.

1. Clone borealis into the folder the `.gitignore` keeps out of git:

   ```sh
   git clone https://github.com/xfangfang/borealis.git switch/library/borealis
   ```

2. Build mpv once. This also clones mpv and libuam into `switch/third_party/`.

   ```sh
   ./switch/build-mpv.sh
   ```

3. Build the app. The script applies the two borealis patches, then builds in the
   devkitPro container.

   ```sh
   ./switch/build.sh
   ```

   The result is `switch/build_switch/MovieArchive.nro`. The Settings screen in
   the app shows the build date and time.

## Run the tests

The host tests use `g++`, `python3` and `bun` (or set `FREEBUFF_BUN`).

```sh
cd switch && ./tests/run_tests.sh
```

## Upload to a console

Put the console in FTP mode, then run:

```sh
./switch/upload.sh            # 192.168.0.78:5000 by default
./switch/upload.sh 192.168.0.79
```

The script copies the `.nro` to `sdmc:/switch/MovieArchive/` and reads it back
to check it. On the card, the app keeps its data in the same folder:
`library.json`, `state.json`, `config.json`, `covers/` and `moviearchive.log`.

## Web app

```sh
cd movie-archive
npm install
npm run dev      # or: npm run build
```

## Notes

- No keys are in the repository. If you sign in with a nostr key, it stays on
  the card in `config.json`.
- The default relays and curators are in `switch/src/nostr/defaults.cpp`. They
  can also be changed on the Settings screen.
- The metadata relays are only for kinds 0 and 10002 (names and relay lists).
  Notes, likes and zaps never go to them.
