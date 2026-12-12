

import { SimplePool, Filter } from 'nostr-tools';
import 'ws';
import { WebSocket } from 'ws';
// @ts-ignore
global.WebSocket = WebSocket;

const pool = new SimplePool();
const RELAYS = [
    'wss://relay.damus.io',
    'wss://relay.primal.net',
    'wss://nos.lol',
    'wss://nostr.mom'
];

async function fetchEvents(relays: string[], filter: any) {
    return new Promise((resolve) => {
        const events: any[] = [];
        console.log("Subscribing with filter:", JSON.stringify(filter));
        // TRY FIX: Pass filter directly if it works, or check if [filter] is the cause
        // Attempt 1: Unwrap array if it was wrapped? No, the original code wrapped it: [filter]
        // Let's try passing 'filter' directly (assuming it's a Filter object) NOT wrapped.
        // But type signature usually expects Filter[].

        // Wait, if I pass [filter], and result is "not an object", it implies [filter] is being sent as the filter.
        // Let's try passing 'filter' (as a single object) to subscribeMany.
        // But first, let's verify if subscribeMany requires array.

        // As a test, I will try BOTH ways or just one. I'll start with [filter] (current broken state) to confirm it breaks here too.
        // Oh wait, I already saw it breaks in the previous run. The previous run used the imported fetchEvents which uses [filter].

        // Now I will test with unwrapped 'filter'.
        // Wait, fetchEvents takes 'filter' as a single object.
        // So here I pass [filter] (array of 1 object).

        const sub = pool.subscribeMany(relays, filter, {
            onevent(event) {
                events.push(event);
            },
            oneose() {
                sub.close();
                resolve(events);
            }
        });

        setTimeout(() => {
            sub.close();
            resolve(events);
        }, 3000);
    });
}
async function run() {
    console.log("Starting fetch test...");
    const filter = { kinds: [1], limit: 10 };
    try {
        const events = await fetchEvents(RELAYS, filter);
        console.log(`Fetched ${events.length} events.`);
    } catch (e) {
        console.error(e);
    }
}

run();
