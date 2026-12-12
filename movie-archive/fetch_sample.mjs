import { SimplePool, nip19 } from 'nostr-tools';
import WebSocket from 'ws';

// Polyfill WebSocket for Node environment if needed (nostr-tools might use global WebSocket)
global.WebSocket = WebSocket;

const pool = new SimplePool();
const relays = ['wss://relay.damus.io', 'wss://relay.primal.net'];

const npub = 'npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3';
const { data: pubkey } = nip19.decode(npub);

console.log(`Fetching notes from ${npub} (${pubkey})...`);

async function fetch() {
    const events = await pool.querySync(relays, {
        kinds: [1],
        authors: [pubkey],
        limit: 5,
    });

    console.log(`Found ${events.length} events.`);
    events.forEach(e => {
        console.log('--- EVENT ---');
        console.log('Content:', e.content);
        console.log('Tags:', e.tags);
    });

    process.exit(0);
}

fetch();
