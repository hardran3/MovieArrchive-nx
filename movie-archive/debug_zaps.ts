
import { SimplePool } from 'nostr-tools';
import 'ws';
import { WebSocket } from 'ws';
// @ts-ignore
global.WebSocket = WebSocket;

const pool = new SimplePool();
const RELAYS = [
    'wss://relay.damus.io',
    'wss://relay.primal.net',
    'wss://nos.lol',
    'wss://nostr.mom',
    'wss://nostr.land'
];

// Honey I Shrunk The Kids ID
const MOVIE_ID = "2956d63ed5bc533c8d2fec71d879df2d5489b3bd1330616b654dd3bf8da860a9";

async function run() {
    console.log("Starting zap fetch diagnostic...");
    console.log("Targeting Movie ID:", MOVIE_ID);

    try {
        const events = await new Promise<any[]>((resolve) => {
            const evs: any[] = [];
            console.log("Subscribing...");
            const sub = pool.subscribeMany(RELAYS, {
                kinds: [9735], // Zap Receipts
                '#e': [MOVIE_ID]
            }, {
                onevent(e) {
                    evs.push(e);
                    console.log(`[Event] Kind ${e.kind} ID: ${e.id.slice(0, 8)}`);
                    console.log(JSON.stringify(e, null, 2));
                },
                oneose() {
                    console.log("[EOSE] All relays finished stored events.");
                    // DO NOT CLOSE immediately to see if events come late
                    // sub.close();
                    // resolve(evs);
                }
            });
            setTimeout(() => {
                console.log("[Timeout] Force closing.");
                sub.close();
                resolve(evs);
            }, 5000);
        });

        console.log(`Fetched ${events.length} zap receipts.`);

        // Calculate total sats
        let totalSats = 0;
        const uniqueZaps = new Set();

        events.forEach(evt => {
            if (uniqueZaps.has(evt.id)) return;
            uniqueZaps.add(evt.id);

            const descTag = evt.tags.find((t: string[]) => t[0] === 'description');
            if (descTag) {
                try {
                    const zapRequest = JSON.parse(descTag[1]);
                    const amountTag = zapRequest.tags.find((t: string[]) => t[0] === 'amount');
                    if (amountTag) {
                        const sats = Math.floor(parseInt(amountTag[1]) / 1000);
                        totalSats += sats;
                    }
                } catch (e) {
                    // console.log("Failed to parse zap description:", e);
                }
            }
        });

        console.log(`Total Unique Zaps: ${uniqueZaps.size}`);
        console.log(`Total Sats: ${totalSats}`);

    } catch (e) {
        console.error(e);
    }

    // Test Batch Limit Hypothesis
    // We will try to simulate a batch of 100 IDs (fake ones + our real one)
    console.log("\nTesting Batch Size Hypothesis (100 IDs)...");
    const fakeIds = Array(99).fill(0).map((_, i) => "00000000000000000000000000000000000000000000000000000000000000" + i.toString().padStart(2, '0'));
    const batch = [...fakeIds, MOVIE_ID];

    try {
        const events = await new Promise<any[]>((resolve) => {
            const evs: any[] = [];
            const sub = pool.subscribeMany(RELAYS, {
                kinds: [9735],
                '#e': batch
            }, {
                onevent(e) { evs.push(e); },
                oneose() { sub.close(); resolve(evs); }
            });
            setTimeout(() => { sub.close(); resolve(evs); }, 5000); // 5s timeout
        });
        console.log(`[Batch 100] Fetched ${events.length} zap receipts.`);
    } catch (e) {
        console.error("Batch fetch failed:", e);
    }

    pool.close(RELAYS);
}

run();
