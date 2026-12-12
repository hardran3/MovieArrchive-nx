
import { WebSocket } from 'ws';
// @ts-ignore
global.WebSocket = WebSocket;

// Mock document for checkAccessibility if needed, though we won't call it.
// @ts-ignore
global.document = {
    createElement: () => ({
        style: {},
    })
};
// @ts-ignore
global.localStorage = {
    getItem: () => null,
    setItem: () => { }
};

import { nostrService, DEFAULT_NPUBS } from './src/services/nostr';

async function run() {
    console.log("Starting profile fetch repro...");
    console.log("NPUBS:", DEFAULT_NPUBS);

    try {
        console.log("Fetching movies...");
        const movies = await nostrService.fetchMovies(DEFAULT_NPUBS);
        console.log(`Fetched ${movies.length} movies.`);

        if (movies.length > 0) {
            const m = movies[0];
            console.log("First movie snippet:", {
                title: m.title,
                pubkey: m.pubkey,
                curator: m.curator
            });

            const moviesWithZap = movies.filter(m => m.curator && m.curator.lud16);
            console.log(`Movies with Lud16 (Zap capable): ${moviesWithZap.length}/${movies.length}`);

            if (moviesWithZap.length === 0) {
                console.error("FAILURE: No movies have curator info with LUD16!");
            } else {
                console.log("SUCCESS: Found movies with Zap info.");
            }
        }
    } catch (e) {
        console.error("Error running repro:", e);
    }

    process.exit(0);
}

run();
