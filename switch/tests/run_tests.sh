#!/usr/bin/env bash
# Builds and runs the host tests for the ported logic (no Switch needed).
set -euo pipefail
cd "$(dirname "$0")"

BUN=${FREEBUFF_BUN:-bun}
mkdir -p build

python3 gen_fixtures.py
"$BUN" gen_reference.ts

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/parser_test parser_test.cpp \
    ../src/core/movie_parser.cpp ../src/core/bech32.cpp ../src/core/library_model.cpp \
    ../src/core/social_stats.cpp ../src/nostr/nip01.cpp ../src/nostr/ws_handshake.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/library_cache_test library_cache_test.cpp \
    ../src/core/library_cache.cpp ../src/core/safe_write.cpp ../src/core/notice.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/watch_state_test watch_state_test.cpp \
    ../src/core/watch_state.cpp ../src/core/safe_write.cpp ../src/core/notice.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/youtube_test youtube_test.cpp \
    ../src/youtube/player_response.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/home_sections_test home_sections_test.cpp \
    ../src/core/home_sections.cpp ../src/core/watch_state.cpp ../src/core/safe_write.cpp \
    ../src/core/notice.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/config_test config_test.cpp \
    ../src/core/config.cpp ../src/core/safe_write.cpp ../src/nostr/defaults.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/outbox_test outbox_test.cpp ../src/core/outbox.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/relay_health_test relay_health_test.cpp ../src/core/relay_health.cpp

g++ -std=c++17 -O2 -Wall -Wextra \
    -I../src -I../third_party/json \
    -o build/notice_test notice_test.cpp ../src/core/notice.cpp

./build/parser_test
./build/library_cache_test
./build/watch_state_test
./build/youtube_test
./build/home_sections_test
./build/config_test
./build/outbox_test
./build/relay_health_test
./build/notice_test
