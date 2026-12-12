
import { SimplePool, nip19 } from 'nostr-tools';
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

const DEFAULT_NPUBS = [
    'npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3',
    'npub1ajm4luujv3r9xskgd9dy9gjeefvydph4ujhzlluz7c5eztdzshjs6vsnez',
    'npub1nmq83muu5v0phkaew96amcwtqzle7u39ummz9nxg6dnnqt3zqjtse7vt4s',
    'npub1v8w2ghcq9pmd6mzs09qcp6sdfn4860cuvvydkauagh7trva0gt9qkxdeu2'
];

const IGNORED_TAGS = ['480p', '720p', '1080p', 'tvstr', 'cinema archive', 'untitled curation'];

function getPubkeys(npubs: string[]) {
    return npubs.map(npub => {
        try {
            const { data } = nip19.decode(npub);
            return data as string;
        } catch (e) {
            return null;
        }
    }).filter((p): p is string => p !== null);
}

function parseMovieNote(event: any): any | null {
    const content = event.content.trim();
    if (!content) return null;

    const eTags = event.tags.filter((t: any) => t[0] === 'e');
    if (eTags.length > 0) {
        const isExplicitReply = eTags.some((t: any) => t[3] === 'reply' || t[3] === 'root');
        if (isExplicitReply) return { error: 'Is explicit reply' };
    }

    const lines = content.split('\n').map((l: any) => l.trim());
    if (lines.length === 0) return { error: 'Empty content lines' };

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

    if (!title) {
        for (const line of lines) {
            if (line && !line.startsWith('http') && !line.startsWith('#') && !line.startsWith('nostr:')) {
                title = line;
                year = 'Unknown';
                break;
            }
        }
    }

    const urlRegex = /https?:\/\/[^\s/$.?#].[^\s]*/gi;
    const urls = content.match(urlRegex) || [];

    const imageUrls = urls.filter((url: string) => url.match(/\.(jpg|jpeg|png|webp|gif|avif)(\?.*)?$/i));
    const videoUrls = urls.filter((url: string) => url.match(/\.(mp4|mov|mkv|webm|m4v)(\?.*)?$/i) || url.includes('archive.org/download/'));

    const youtubeRegex = /(?:youtube\.com\/(?:shorts\/|embed\/|v\/|watch\?v=|.*[?&]v=)|youtu\.be\/)([^"&?\/\s]{11})/i;
    const youtubeUrls = urls.filter((url: string) => url.match(youtubeRegex));

    let videoUrl = videoUrls[0];
    let videoType: 'file' | 'youtube' = 'file';

    if (!videoUrl && youtubeUrls.length > 0) {
        const match = youtubeUrls[0].match(youtubeRegex);
        if (match) {
            const videoId = match[1];
            videoUrl = `https://www.youtube.com/embed/${videoId}?autoplay=1&rel=0`;
            videoType = 'youtube';
        }
    }

    if (!title && videoUrl) {
        title = 'Untitled Curation';
        year = 'Unknown';
    }

    if (!videoUrl) return { error: 'No video URL found' };

    return {
        id: event.id,
        title,
        year,
        videoUrl,
        videoType,
        createdAt: event.created_at,
    };
}

async function run() {
    console.log("Starting recent movie fetch diagnostics...");
    const pubkeys = getPubkeys(DEFAULT_NPUBS);

    // Fetch last 20 events regardless of kind 1 or not just to see
    const events = await new Promise<any[]>((resolve) => {
        const evs: any[] = [];
        const sub = pool.subscribeMany(RELAYS, {
            authors: pubkeys,
            kinds: [1],
            limit: 20
        }, {
            onevent(e) { evs.push(e); },
            oneose() { sub.close(); resolve(evs); }
        });
        setTimeout(() => { sub.close(); resolve(evs); }, 3000);
    });

    console.log(`Fetched ${events.length} recent note (kind 1) events.`);

    events.sort((a, b) => b.created_at - a.created_at);

    events.forEach(e => {
        const date = new Date(e.created_at * 1000).toLocaleString();
        const parsed = parseMovieNote(e);
        if (parsed && !parsed.error) {
            console.log(`[OK] ${date} - ${parsed.title} (${parsed.year}) - ID: ${parsed.id}`);
            if (parsed.title.includes("Honey")) {
                console.log("!!! FOUND HONEY: ", parsed.id);
            }
        } else {
            console.log(`[FAIL] ${date} - ID: ${e.id.slice(0, 8)} - Reason: ${parsed?.error || 'Unknown'}`);
            console.log(`       Content Preview: ${e.content.slice(0, 50)}...`);
        }
    });

    pool.close(RELAYS);
}

run();
