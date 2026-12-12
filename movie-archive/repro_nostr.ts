
import { SimplePool, nip19 } from 'nostr-tools';
import { WebSocket } from 'ws';

// Polyfill WebSocket
// @ts-ignore
global.WebSocket = WebSocket;

async function run() {
    console.log("Starting reproduction script...");

    const pool = new SimplePool();
    const RELAYS = [
        'wss://relay.damus.io',
        'wss://relay.primal.net',
        'wss://nos.lol',
        'wss://nostr.mom'
    ];

    const DEFAULT_NPUBS = [
        'npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3',
        'npub1ajm4luujv3r9xskgd9dy9gjeefvydph4ujhzlluz7c5eztdzshjs6vsnez',
        'npub1nmq83muu5v0phkaew96amcwtqzle7u39ummz9nxg6dnnqt3zqjtse7vt4s',
        'npub1v8w2ghcq9pmd6mzs09qcp6sdfn4860cuvvydkauagh7trva0gt9qkxdeu2'
    ];

    console.log("Decoding npubs...");
    const pubkeys = DEFAULT_NPUBS.map(npub => {
        try {
            const { data } = nip19.decode(npub);
            return data as string;
        } catch (e) {
            console.error(`Failed to decode ${npub}`, e);
            return null;
        }
    }).filter((p): p is string => p !== null);

    console.log(`Decoded ${pubkeys.length} pubkeys.`);

    // Test converting filters to array vs object
    const filter = {
        kinds: [1],
        authors: pubkeys,
        limit: 20
    };

    console.log("Fetching events (Kind 1) with filters array...");
    // Try passing ARRAY first (as currently implemented)
    // If this fails, we try object next.

    // BUT wait, we want to fix it.
    // Let's try passing OBJECT directly, OR flattened array?
    // If subscribeMany takes (..., filters, ...), filters should be Array.
    // If I pass `[filter]`, it should work. 
    // Maybe the issue is `author` vs `authors`? No, `authors` is correct.

    // NOTE: If this script STILL fails with `[filter]`, then the "bad req" comes from something else.
    // Let's print the error detail if possible.

    try {
        const events = await new Promise<any[]>((resolve) => {
            const events: any[] = [];
            let eoseCount = 0;

            // ATTEMPT 1: Pass array (Standard)
            const sub = pool.subscribeMany(RELAYS, [filter], {

                // ATTEMPT 2: Pass object (If signature is wrong)
                // const sub = pool.subscribeMany(RELAYS, filter as any, {

                onevent(event) {
                    // console.log("Got event:", event.id);
                    events.push(event);
                },
                oneose() {
                    eoseCount++;
                    // console.log(`EOSE from a relay. Total: ${eoseCount}/${RELAYS.length}`);
                }
            });

            setTimeout(() => {
                console.log("Timeout reached!");
                sub.close();
                resolve(events);
            }, 5000);
        });

        console.log(`Fetched ${events.length} events with [filter].`);
    } catch (e) {
        console.error("Error fetching with [filter]:", e);
    }

    // Test 2: Pass Object
    try {
        console.log("Fetching events (Kind 1) with single filter object...");
        const events = await new Promise<any[]>((resolve) => {
            const events: any[] = [];
            let eoseCount = 0;

            // @ts-ignore
            const sub = pool.subscribeMany(RELAYS, filter, {
                onevent(event) {
                    events.push(event);
                },
                oneose() {
                    eoseCount++;
                }
            });

            setTimeout(() => {
                console.log("Timeout reached!");
                sub.close();
                resolve(events);
            }, 5000);
        });
        console.log(`Fetched ${events.length} events with filter (object).`);
    } catch (e) {
        console.error("Error fetching with object:", e);
    }

    process.exit(0);
}

run();
