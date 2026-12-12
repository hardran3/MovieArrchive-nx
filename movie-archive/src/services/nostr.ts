import { SimplePool, nip19 } from 'nostr-tools';
import type { Movie } from '../types';

interface NostrEvent {
    id: string;
    pubkey: string;
    created_at: number;
    kind: number;
    tags: string[][];
    content: string;
    sig: string;
}

const pool = new SimplePool();
const RELAYS = [
    'wss://relay.damus.io',
    'wss://relay.primal.net',
    'wss://nos.lol',
    'wss://nostr.mom',
    'wss://nostr.land'
];

// Main curator + new curator
export const DEFAULT_NPUBS = [
    'npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3',
    'npub1ajm4luujv3r9xskgd9dy9gjeefvydph4ujhzlluz7c5eztdzshjs6vsnez',
    'npub1nmq83muu5v0phkaew96amcwtqzle7u39ummz9nxg6dnnqt3zqjtse7vt4s',
    'npub1v8w2ghcq9pmd6mzs09qcp6sdfn4860cuvvydkauagh7trva0gt9qkxdeu2'
];
// 'kinostr' is the name of the network, not a kind of film: it is never a genre.
const IGNORED_TAGS = ['480p', '720p', '1080p', 'tvstr', 'kinostr', 'cinema archive', 'untitled curation'];

let activeMoviesFetch: Promise<Movie[]> | null = null; // Promise-based lock to prevent race conditions
// Cache for curator relays to avoid re-fetching in fetchSocialStats
const curatorRelayCache = new Map<string, string[]>();

// Persistent Curator Profile Cache
const curatorProfileCache = new Map<string, any>();
try {
    const saved = localStorage.getItem('movie_archive_profile_cache');
    if (saved) {
        const entries = JSON.parse(saved);
        entries.forEach(([pk, profile]: [string, any]) => curatorProfileCache.set(pk, profile));
    }
} catch (e) { }

function saveProfileCache() {
    try {
        const entries = Array.from(curatorProfileCache.entries());
        localStorage.setItem('movie_archive_profile_cache', JSON.stringify(entries));
    } catch (e) { }
}

// --- RELAY HEALTH & BACKOFF ---
const relayHealth = new Map<string, { failures: number, lastAttempt: number }>();
const MAX_FAILURES = 3;
const BACKOFF_MS = [30000, 300000, 1800000]; // 30s, 5m, 30m

function getHealthyRelays(candidateRelays: string[]): string[] {
    const now = Date.now();
    return candidateRelays.filter(url => {
        const health = relayHealth.get(url);
        if (!health) return true;
        if (health.failures >= MAX_FAILURES) return false;
        const waitTime = BACKOFF_MS[health.failures - 1] || 1800000;
        return now - health.lastAttempt >= waitTime;
    });
}

function recordRelayFailure(url: string) {
    const health = relayHealth.get(url) || { failures: 0, lastAttempt: 0 };
    health.failures++;
    health.lastAttempt = Date.now();
    relayHealth.set(url, health);
}

function recordRelaySuccess(url: string) {
    if (relayHealth.has(url)) relayHealth.delete(url);
}

async function probeRelay(url: string) {
    const health = relayHealth.get(url);
    const now = Date.now();
    if (health) {
        if (health.failures >= MAX_FAILURES) return;
        const waitTime = BACKOFF_MS[health.failures - 1] || 1800000;
        if (now - health.lastAttempt < waitTime) return;
    }

    try {
        // Attempt a quick connection test
        await pool.ensureRelay(url);
        recordRelaySuccess(url);
    } catch (e) {
        recordRelayFailure(url);
    }
}
// -----------------------------

export const nostrService = {
    getPubkeys: (npubs: string[]) => {
        return npubs.map(npub => {
            try {
                const { data } = nip19.decode(npub);
                return data as string;
            } catch (e) {
                console.warn(`Failed to decode npub: ${npub}`, e);
                return null;
            }
        }).filter((p): p is string => p !== null);
    },

    getBolt11Amount: (bolt11: string): number => {
        // Simple regex to extract amount from invoice
        // lnbc100n... -> 100 nano BTC
        const match = bolt11.match(/^lnbc(\d+)([munp]?)/);
        if (!match) return 0;

        const value = parseInt(match[1]);
        const multiplier = match[2];

        let btcValue = 0;
        switch (multiplier) {
            case 'm': btcValue = value * 0.001; break;
            case 'u': btcValue = value * 0.000001; break;
            case 'n': btcValue = value * 0.000000001; break;
            case 'p': btcValue = value * 0.000000000001; break;
            default: return 0;
        }

        // Return SATs
        return Math.floor(btcValue * 100000000);
    },
    // ... (omitting unchanged parts for brevity if tool supports it, but replace_file_content needs context)
    // Wait, I can just target the IGNORED_TAGS line and the parsing logic separately or use multi_replace.
    // Let's use replace_file_content on the whole block or multi_replace.
    // I'll use multi_replace to be precise.


    fetchEvents: async (relays: string[], filter: any, mode: 'fast' | 'complete' = 'fast', timeoutMs: number = 5000, lingerMs: number = 0): Promise<NostrEvent[]> => {
        const healthyRelays = getHealthyRelays(relays);
        if (healthyRelays.length === 0) return [];

        return new Promise((resolve) => {
            const events: NostrEvent[] = [];
            let resolved = false;

            const closeAndResolve = () => {
                if (!resolved) {
                    resolved = true;
                    sub.close();
                    resolve(events);
                }
            };

            const sub = pool.subscribeMany(healthyRelays, filter, {
                onevent(event) {
                    if (!resolved) {
                        events.push(event as NostrEvent);
                        if (mode === 'fast') {
                            closeAndResolve();
                        }
                    }
                },
                oneose() {
                    if (!resolved) {
                        if (lingerMs > 0) {
                            setTimeout(closeAndResolve, lingerMs);
                        } else {
                            closeAndResolve();
                        }
                    }
                }
            });

            // Fallback timeout
            setTimeout(closeAndResolve, timeoutMs);
        });
    },

    fetchMovies: async (npubs: string[], since?: number): Promise<Movie[]> => {
        if (activeMoviesFetch) {
            console.log("[fetchMovies] Scan already in progress, joining existing promise.");
            return activeMoviesFetch;
        }

        // Proactively probe default relays on boot
        RELAYS.forEach(url => probeRelay(url));

        const fetchPromise = (async () => {
            const profileMap = new Map<string, any>();
            const allEvents: NostrEvent[] = [];

            try {
                const pubkeys = nostrService.getPubkeys(npubs);

                // 1. PHASE 1: Discover Relays 
                const missingRelayInfo = pubkeys.filter(pk => !curatorRelayCache.has(pk));
                if (!since || missingRelayInfo.length > 0) {
                    console.log(`[fetchMovies] Phase 1: Refreshing relay info for ${since ? missingRelayInfo.length : pubkeys.length} curators...`);
                    const profilingEvents = await nostrService.fetchEvents(RELAYS, {
                        kinds: [0, 10002],
                        authors: since ? missingRelayInfo : pubkeys
                    }, 'complete');

                    profilingEvents.forEach(p => {
                        if (p.kind === 0) {
                            try { profileMap.set(p.pubkey, JSON.parse(p.content)); } catch (e) { }
                        } else if (p.kind === 10002) {
                            const relays: string[] = [];
                            p.tags.forEach(tag => {
                                if (tag[0] === 'r' && (!tag[2] || tag[2] === 'write')) {
                                    const url = tag[1].replace(/\/$/, '');
                                    if (url.startsWith('wss://') && !url.includes('nostr.band')) {
                                        relays.push(url);
                                    }
                                }
                            });
                            if (relays.length > 0) {
                                relays.forEach(url => probeRelay(url)); // Fire and forget probe
                                curatorRelayCache.set(p.pubkey, relays);
                                try {
                                    const entries = Array.from(curatorRelayCache.entries());
                                    localStorage.setItem('movie_archive_relay_cache', JSON.stringify(entries));
                                } catch (e) { }
                            }
                        }
                    });
                }

                const updateProfile = (event: NostrEvent) => {
                    if (event.kind === 0) {
                        try { profileMap.set(event.pubkey, JSON.parse(event.content)); } catch (e) { }
                    }
                };

                // 2. PHASE 2: Parallel Fetching
                console.log(`[fetchMovies] Phase 2: Fetching movies for ${pubkeys.length} curators (since: ${since || 'start'})...`);

                const curatorResults = await Promise.all(pubkeys.map(async (pubkey) => {
                    const curatorEvents: NostrEvent[] = [];
                    let until: number | undefined = undefined;
                    const curatorRelays = [...new Set([...RELAYS, ...(curatorRelayCache.get(pubkey) || [])])];

                    if (!since) {
                        try {
                            const profileEvents = await nostrService.fetchEvents(curatorRelays, { kinds: [0], authors: [pubkey], limit: 1 });
                            if (profileEvents.length > 0) updateProfile(profileEvents[0]);
                        } catch (e) { }
                    }

                    const loops = since ? 3 : 50;
                    for (let i = 0; i < loops; i++) {
                        const filter: any = { kinds: [1, 0], authors: [pubkey], limit: 500 };
                        if (until) filter.until = until;
                        if (since) filter.since = since;

                        const events = await nostrService.fetchEvents(curatorRelays, filter, 'complete');
                        if (events.length === 0) break;

                        curatorEvents.push(...events);
                        if (events.length < 500 && !since) break;

                        const oldest = Math.min(...events.map(e => e.created_at));
                        if (until === oldest || (until && oldest >= until)) {
                            until = oldest - 1;
                        } else {
                            until = oldest;
                        }
                        if (i > 0 && events.length > 0 && curatorEvents.length > 50000) break;
                    }
                    return curatorEvents;
                }));

                allEvents.push(...curatorResults.flat());

                const movies: Movie[] = [];
                const uniqueEvents: NostrEvent[] = Array.from(new Map(allEvents.map((e: NostrEvent) => [e.id, e])).values());

                uniqueEvents.sort((a, b) => b.created_at - a.created_at);

                uniqueEvents.forEach(e => {
                    if (e.kind === 0) {
                        try {
                            const content = JSON.parse(e.content);
                            const existing = profileMap.get(e.pubkey);
                            if (!existing || e.created_at > (existing._created_at || 0)) {
                                profileMap.set(e.pubkey, { ...content, _created_at: e.created_at });
                            }
                        } catch (ex) { }
                    }
                });

                for (const event of uniqueEvents) {
                    if (event.kind !== 1) continue;
                    const movie = parseMovieNote(event);
                    if (movie) {
                        // Use persistent cache first, then profileMap from this scan
                        const profile = curatorProfileCache.get(event.pubkey) || profileMap.get(event.pubkey);
                        if (profile) {
                            movie.curator = {
                                name: profile.name || profile.display_name,
                                picture: profile.picture,
                                lud16: profile.lud16,
                                about: profile.about
                            };
                            // Ensure it's in cache for next time
                            if (!curatorProfileCache.has(event.pubkey)) {
                                curatorProfileCache.set(event.pubkey, profile);
                                saveProfileCache();
                            }
                        }
                        movies.push(movie);
                    }
                }
                console.log(`[fetchMovies] Parsed ${movies.length} valid movies.`);
                return movies;

            } catch (e) {
                console.error("[fetchMovies] Critical fail:", e);
                return [];
            } finally {
                activeMoviesFetch = null;
            }
        })();

        activeMoviesFetch = fetchPromise;
        return fetchPromise;
    },

    // New helper to reliably load profiles for cached movies
    enrichMoviesWithProfiles: async (movies: Movie[]): Promise<Movie[]> => {
        const pubkeys = [...new Set(movies.map(m => m.pubkey))];
        if (pubkeys.length === 0) return movies;

        const profileMap = new Map<string, any>();

        // Use default relays + cache
        let allRelays = [...RELAYS];
        pubkeys.forEach(pk => {
            const cached = curatorRelayCache.get(pk);
            if (cached) allRelays.push(...cached);
        });
        allRelays = [...new Set(allRelays)];

        try {
            const events = await nostrService.fetchEvents(allRelays, {
                kinds: [0],
                authors: pubkeys
            }, 'complete');
            events.forEach(e => {
                try {
                    const profile = JSON.parse(e.content);
                    profileMap.set(e.pubkey, profile);
                    curatorProfileCache.set(e.pubkey, profile);
                } catch (e) { }
            });
            saveProfileCache();
        } catch (e) { console.warn("Profile enrichment failed", e); }

        return movies.map(m => {
            const profile = profileMap.get(m.pubkey);
            if (profile) {
                return {
                    ...m,
                    curator: {
                        name: profile.name || profile.display_name,
                        picture: profile.picture,
                        lud16: profile.lud16,
                        about: profile.about
                    }
                };
            }
            return m;
        });
    },

    fetchSocialStats: async (movies: Movie[], onUpdate?: (updates: Map<string, any>) => void, myPubkey?: string) => {
        const authorPubkeys = [...new Set(movies.map(m => m.pubkey))];
        let dynamicRelays = [...RELAYS];

        authorPubkeys.forEach(pubkey => {
            const relays = curatorRelayCache.get(pubkey);
            if (relays) dynamicRelays.push(...relays);
        });

        dynamicRelays = [...new Set(dynamicRelays)];

        const BATCH_SIZE = 20; // Reduced from 100 to avoid relay complexity limits
        const movieIds = movies.map(m => m.id);
        const batches: string[][] = [];

        for (let i = 0; i < movieIds.length; i += BATCH_SIZE) {
            batches.push(movieIds.slice(i, i + BATCH_SIZE));
        }

        // Concurrency control: process up to 3 batches in parallel
        const CONCURRENCY = 3;
        const processBatch = async (batch: string[]) => {
            try {
                const queries = [
                    nostrService.fetchEvents(dynamicRelays, {
                        kinds: [7, 9735],
                        '#e': batch
                    }, 'complete', 31000, 2000) // Increased for completeness + 2s linger
                ];

                if (myPubkey) {
                    queries.push(nostrService.fetchEvents(dynamicRelays, {
                        kinds: [7],
                        authors: [myPubkey],
                        '#e': batch
                    }, 'complete', 5000));
                }

                const results = await Promise.all(queries);
                const interactEvents = results.flat();
                const uniqueEvents = Array.from(new Map(interactEvents.map(e => [e.id, e])).values());

                const updates = new Map<string, { likes: number, zapAmount: number, userReaction?: string }>();
                batch.forEach(id => updates.set(id, { likes: 0, zapAmount: 0 }));

                uniqueEvents.forEach(evt => {
                    const eTag = evt.tags.find(t => t[0] === 'e' && batch.includes(t[1]));
                    if (!eTag) return;

                    const stats = updates.get(eTag[1]);
                    if (!stats) return;

                    if (evt.kind === 7) {
                        stats.likes++;
                        if (myPubkey && evt.pubkey.toLowerCase() === myPubkey.toLowerCase()) {
                            stats.userReaction = evt.content;
                        }
                    } else if (evt.kind === 9735) {
                        let amountSats = 0;

                        // 1. Try to get amount from description tag (standard NIP-57)
                        const descTag = evt.tags.find(t => t[0] === 'description');
                        if (descTag) {
                            try {
                                const zapRequest = JSON.parse(descTag[1]);
                                const amountTag = zapRequest.tags.find((t: string[]) => t[0] === 'amount');
                                if (amountTag) {
                                    amountSats = Math.floor(parseInt(amountTag[1]) / 1000);
                                }
                            } catch (e) { }
                        }

                        // 2. Fallback: Parse from bolt11 invoice if amount missing in description
                        if (amountSats === 0) {
                            const bolt11Tag = evt.tags.find(t => t[0] === 'bolt11');
                            if (bolt11Tag) {
                                amountSats = nostrService.getBolt11Amount(bolt11Tag[1]);
                            }
                        }

                        stats.zapAmount += amountSats;
                    }
                });

                if (uniqueEvents.length > 0 && onUpdate) {
                    onUpdate(updates);
                }

            } catch (e) {
                console.warn(`Failed stats for batch`, e);
            }
        };

        // Run batches with concurrency limit
        const active = new Set();
        for (const batch of batches) {
            if (active.size >= CONCURRENCY) {
                await Promise.race(active);
            }
            const p = processBatch(batch).finally(() => active.delete(p));
            active.add(p);
        }
        await Promise.all(active);
    },

    publishReaction: async (movie: Movie, signer: (e: any) => Promise<any>): Promise<void> => {
        // Discover relays for this specific movie curator to ensure they see it
        const relays = new Set([...RELAYS]);
        try {
            const relayList = await nostrService.fetchEvents(RELAYS, { kinds: [10002], authors: [movie.pubkey] });
            relayList.forEach(e => e.tags.forEach(t => {
                if (t[0] === 'r' && (!t[2] || t[2] === 'read')) relays.add(t[1]);
            }));
        } catch (e) { /* ignore */ }

        const event = {
            kind: 7,
            created_at: Math.floor(Date.now() / 1000),
            colors: [], // some clients use this?
            tags: [
                ['e', movie.id],
                ['p', movie.pubkey]
            ],
            content: '🍿',
            pubkey: '' // will be filled by signer
        };

        const signed = await signer(event);
        await Promise.any(pool.publish([...relays], signed));

        // Optimistic update handled by caller
    },

    getZapInvoice: async (movie: Movie, amountSats: number, signer: (e: any) => Promise<any>, comment: string = '🍿'): Promise<string | null> => {
        if (!movie.curator?.lud16) throw new Error('No Lightning Address for this curator');

        // 1. Resolve LUD16
        const [name, domain] = movie.curator.lud16.split('@');
        const res = await fetch(`https://${domain}/.well-known/lnurlp/${name}`);
        const lnurlData = await res.json();

        if (!lnurlData.allowsNostr || !lnurlData.nostrPubkey) {
            throw new Error('Curator wallet does not support NIP-57 Zaps');
        }

        // 2. Create Zap Request (Kind 9734)
        const zapRequest = {
            kind: 9734,
            created_at: Math.floor(Date.now() / 1000),
            tags: [
                ['p', movie.pubkey],
                ['e', movie.id],
                ['relays', ...RELAYS], // Hint where we saw the note
                ['amount', (amountSats * 1000).toString()],
                ['lnurl', lnurlData.callback] // Optional but good practice
            ],
            content: comment,
            pubkey: '' // signer will fill
        };

        const signedZapRequest = await signer(zapRequest);
        const encodedZapRequest = encodeURI(JSON.stringify(signedZapRequest));

        // 3. Get Invoice from Callback
        const callbackUrl = `${lnurlData.callback}?amount=${amountSats * 1000}&nostr=${encodedZapRequest}&lnurl=${movie.curator.lud16}`;
        const invoiceRes = await fetch(callbackUrl);
        const invoiceData = await invoiceRes.json();

        if (invoiceData.pr) return invoiceData.pr;
        return null; // fallback
    },

    getLightningInvoice: async (lnAddress: string, amountSats: number): Promise<string | null> => {
        try {
            const [name, domain] = lnAddress.split('@');
            const res = await fetch(`https://${domain}/.well-known/lnurlp/${name}`);
            const lnurlData = await res.json();

            if (lnurlData.status === 'ERROR') {
                throw new Error(lnurlData.reason || 'Invalid LNURL response');
            }

            const callback = lnurlData.callback;
            const amountMsat = amountSats * 1000;

            const invoiceRes = await fetch(`${callback}?amount=${amountMsat}`);
            const invoiceData = await invoiceRes.json();

            if (invoiceData.status === 'ERROR') {
                throw new Error(invoiceData.reason || 'Failed to fetch invoice');
            }

            return invoiceData.pr || null;
        } catch (e) {
            console.error('Anonymous invoice generation failed:', e);
            throw e;
        }
    },

    checkAccessibility: async (movie: Movie): Promise<boolean> => {
        const CACHE_PREFIX = 'movie_accessibility_';
        const CACHE_DURATION = 1000 * 60 * 60 * 24 * 7; // 7 days (Optimization)

        const cacheKey = `${CACHE_PREFIX}${movie.videoUrl}`;

        // Check cache first
        try {
            const cached = localStorage.getItem(cacheKey);
            if (cached) {
                const { status, timestamp } = JSON.parse(cached);
                if (Date.now() - timestamp < CACHE_DURATION) {
                    return status;
                }
            }
        } catch (e) {
            console.warn('Failed to read from cache', e);
        }

        // PERFORM ACTUAL CHECK
        if (movie.videoType === 'youtube') return true;
        const isAccessible = await checkUrl(movie.videoUrl);
        if (!isAccessible) console.warn(`[Accessibility] Movie marked unreachable: ${movie.title} (${movie.videoUrl})`);

        // Update cache
        try {
            localStorage.setItem(cacheKey, JSON.stringify({
                status: isAccessible,
                timestamp: Date.now()
            }));
        } catch (e) {
            console.warn('Failed to write to cache', e);
        }

        return isAccessible;
    },

    fetchProfiles: async (pubkeys: string[]): Promise<Map<string, any>> => {
        const profileMap = new Map<string, any>();
        if (pubkeys.length === 0) return profileMap;

        try {
            const profiles = await pool.querySync(RELAYS, {
                kinds: [0],
                authors: pubkeys
            });

            profiles.forEach(p => {
                try {
                    const content = JSON.parse(p.content);
                    profileMap.set(p.pubkey, content);
                } catch (e) {
                    // Ignore
                }
            });
        } catch (e) { console.warn("Failed to fetch profiles", e); }

        return profileMap;
    },

    fetchProfile: async (pubkey: string): Promise<any | null> => {
        const profiles = await nostrService.fetchProfiles([pubkey]);
        return profiles.get(pubkey) || null;
    },

    subscribeToZapReceipt: (movieId: string, callback: (amountSats: number) => void) => {
        const sub = pool.subscribeMany(RELAYS, {
            kinds: [9735],
            '#e': [movieId],
            since: Math.floor(Date.now() / 1000)
        } as any, {
            onevent(event) {
                try {
                    const descTag = event.tags.find(t => t[0] === 'description');
                    if (descTag) {
                        const zapRequest = JSON.parse(descTag[1]);
                        const amountTag = zapRequest.tags.find((t: string[]) => t[0] === 'amount');
                        if (amountTag) {
                            const sats = Math.floor(parseInt(amountTag[1]) / 1000);
                            callback(sats);
                        } else {
                            // Fallback in live subscription too
                            const bolt11Tag = event.tags.find(t => t[0] === 'bolt11');
                            if (bolt11Tag) {
                                const sats = nostrService.getBolt11Amount(bolt11Tag[1]);
                                if (sats > 0) callback(sats);
                            }
                        }
                    }
                } catch (e) {
                    console.error("Failed to parse zap receipt", e);
                }
            },
            oneose() { } // live subscription
        });
        return sub; // Return closer
    }
};

function parseMovieNote(event: NostrEvent): Movie | null {
    const content = event.content.trim();
    if (!content) return null;

    // Check if it's a deep-threaded reply
    const eTags = event.tags.filter(t => t[0] === 'e');
    if (eTags.length > 0) {
        // Only skip if it's explicitly marked as a reply or root of a thread (meaning this note has a parent)
        // If it's just a mention (no marker) or marked as 'mention', we let it through.
        const isExplicitReply = eTags.some(t => t[3] === 'reply' || t[3] === 'root');
        if (isExplicitReply) return null;
    }

    // Use lines but more flexibly
    const lines = content.split('\n').map((l: any) => l.trim());
    if (lines.length === 0) return null;

    // Extract Title and Year (regex search instead of strict line 0)
    let title = '';
    let year = '';
    const titleYearRegex = /(.*?)\s\((\d{4})\)/;

    for (const line of lines) {
        const match = line.match(titleYearRegex);
        if (match) {
            title = match[1].trim();
            year = match[2];
            break;
        }
    }

    // If no Title(Year) found, search for the first line that isn't a URL or hashtag
    if (!title) {
        for (const line of lines) {
            if (line && !line.startsWith('http') && !line.startsWith('#') && !line.startsWith('nostr:')) {
                title = line;
                year = 'Unknown';
                break;
            }
        }
    }

    // Extract all URLs
    const urlRegex = /https?:\/\/[^\s/$.?#].[^\s]*/gi;
    const urls = content.match(urlRegex) || [];

    // Filter out common image and video formats
    const imageUrls = urls.filter((url: string) => url.match(/\.(jpg|jpeg|png|webp|gif|avif)(\?.*)?$/i));
    const videoUrls = urls.filter((url: string) => url.match(/\.(mp4|mov|mkv|webm|m4v)(\?.*)?$/i) || url.includes('archive.org/download/'));

    // Improved YouTube detection (including shorts)
    const youtubeRegex = /(?:youtube\.com\/(?:shorts\/|embed\/|v\/|watch\?v=|.*[?&]v=)|youtu\.be\/)([^"&?\/\s]{11})/i;
    const youtubeUrls = urls.filter((url: string) => url.match(youtubeRegex));

    let videoUrl = videoUrls[0];
    let videoType: 'file' | 'youtube' = 'file';
    let autoThumbnail: string | null = null;

    if (!videoUrl && youtubeUrls.length > 0) {
        const match = youtubeUrls[0].match(youtubeRegex);
        if (match) {
            const videoId = match[1];
            videoUrl = `https://www.youtube.com/embed/${videoId}?autoplay=1&rel=0`;
            videoType = 'youtube';
            autoThumbnail = `https://img.youtube.com/vi/${videoId}/maxresdefault.jpg`;
        }
    }

    // If we have a video but no title yet, use a fallback
    if (!title && videoUrl) {
        title = 'Untitled Curation';
        year = 'Unknown';
    }

    if (!videoUrl) return null;

    // Determine cover image
    let imageUrl = imageUrls[0];

    // Fallbacks
    if (!imageUrl) {
        if (videoType === 'youtube' && autoThumbnail) {
            imageUrl = autoThumbnail;
        } else {
            // Find any URL that probably isn't the video itself
            imageUrl = urls.find((u: string) => u !== videoUrl && !videoUrls.includes(u) && !youtubeUrls.includes(u)) || '';
        }
    }

    // If still no image, use a placeholder
    if (!imageUrl && videoUrl) {
        imageUrl = `https://placehold.co/400x600/050505/cyan?text=Cinema+Archive`;
    }

    if (!videoUrl) return null;

    // Filter out unwanted tags
    const resolutionTags = ['480p', '720p', '1080p'];
    const genres = event.tags
        .filter(t => t[0] === 't')
        .map(t => t[1])
        .filter(t => !IGNORED_TAGS.includes(t.toLowerCase()) && !resolutionTags.includes(t.toLowerCase()))
        .map(g => g.charAt(0).toUpperCase() + g.slice(1).toLowerCase()); // Normalize to Title Case

    const titleTag = event.tags.find(t => t[0] === 'title');
    // If a title tag exists, use it, otherwise keep the title extracted from content
    if (titleTag) {
        title = titleTag[1];
    }

    // Clean "Title: " prefix if present
    title = title.replace(/^Title:\s*/i, '');

    // If no tags, maybe look for hashtags in content
    if (genres.length === 0) {
        const hashtagRegex = /#(\w+)/g;
        let match;
        while ((match = hashtagRegex.exec(content)) !== null) {
            const tag = match[1].toLowerCase();
            if (!IGNORED_TAGS.includes(tag) && !resolutionTags.includes(tag)) {
                genres.push(tag.charAt(0).toUpperCase() + tag.slice(1).toLowerCase());
            }
        }
    }

    return {
        id: event.id,
        title,
        year,
        coverImage: imageUrl,
        videoUrl,
        videoType,
        genres: [...new Set(genres)], // Unique genres
        createdAt: event.created_at,
        pubkey: event.pubkey,
    };
}

// Removed filterAccessibleMovies as it's no longer used internally

async function checkUrl(url: string): Promise<boolean> {
    try {
        // HEAD request is 99% faster and uses almost no bandwidth
        await fetch(url, {
            method: 'HEAD',
            mode: 'no-cors' // Use no-cors to bypass potential strict CORS blocks on HEAD
        });

        // With no-cors, we can't see status, but if it doesn't throw, it likely exists.
        // For standard fetch, we check ok.
        return true;
    } catch (e) {
        // Fallback to a tiny GET request if HEAD is rejected
        try {
            const controller = new AbortController();
            const timeout = setTimeout(() => controller.abort(), 3000);

            await fetch(url, {
                method: 'GET',
                signal: controller.signal,
                headers: { 'Range': 'bytes=0-0' } // Only fetch 1 byte
            });
            clearTimeout(timeout);
            return true;
        } catch (e2) {
            console.warn(`[checkUrl] Failed for ${url}:`, e2);
            return false;
        }
    }
}
