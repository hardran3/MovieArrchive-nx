
import { nostrService, DEFAULT_NPUBS } from './src/services/nostr';
import 'ws';
import { WebSocket } from 'ws';
// @ts-ignore
global.WebSocket = WebSocket;

// Mock localStorage
const localStorageMock = {
    getItem: (key: string) => null,
    setItem: (key: string, value: string) => { },
    removeItem: (key: string) => { },
    clear: () => { }
};
// @ts-ignore
global.localStorage = localStorageMock;

async function run() {
    console.log("Starting movie fetch test...");
    try {
        const movies = await nostrService.fetchMovies(DEFAULT_NPUBS);
        console.log(`Fetched ${movies.length} movies.`);
        if (movies.length > 0) {
            console.log("Sample movie:", JSON.stringify(movies[0], null, 2));
        } else {
            console.warn("No movies found! Check relays or npubs.");
        }
    } catch (e) {
        console.error("Error fetching movies:", e);
    }
}

run();
