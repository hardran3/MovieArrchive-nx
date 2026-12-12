import { SimplePool, nip19 } from 'nostr-tools';
import WebSocket from 'ws';

// Polyfill WebSocket
global.WebSocket = WebSocket;

const pool = new SimplePool();
const relays = ['wss://relay.damus.io', 'wss://relay.primal.net', 'wss://nos.lol', 'wss://nostr.mom'];
const npub = 'npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3';
const { data: pubkey } = nip19.decode(npub);

const IGNORED_TAGS = ['film', 'movie', 'movies', 'kinostr', 'cinema', 'asknostr'];

function parseMovieNote(event) {
    const content = event.content.trim();
    if (!content) return null;

    const lines = content.split('\n').map(l => l.trim());
    if (lines.length === 0) return null;

    let title = '';
    const titleYearRegex = /(.*?)\s\((\d{4})\)/;

    for (const line of lines) {
        const match = line.match(titleYearRegex);
        if (match) {
            title = match[1].trim();
            break;
        }
    }

    if (!title && lines[0]) {
        if (!lines[0].startsWith('http') && !lines[0].startsWith('#') && !lines[0].startsWith('nostr:')) {
            title = lines[0];
        }
    }

    if (!title) return null;

    // Check if this is the "2010" movie (Title: 2010: The Year We Make Contact, or just 2010)
    if (!title.includes('2010')) return null;

    const urlRegex = /https?:\/\/[^\s/$.?#].[^\s]*/gi;
    const urls = content.match(urlRegex) || [];
    const imageUrls = urls.filter(url => url.match(/\.(jpg|jpeg|png|webp|gif|avif)/i));
    const videoUrls = urls.filter(url => url.match(/\.(mp4|mov|mkv|webm|m4v)$/i) || url.includes('archive.org/download/'));

    const videoUrl = videoUrls[0] || (urls.length > 1 ? urls.find(u => !imageUrls.includes(u)) : null);

    if (videoUrl) {
        return { title, videoUrl, id: event.id };
    }
    return null;
}

async function main() {
    console.log('Scanning for "2010" movie...');
    let until = undefined;
    const limit = 100;

    // Search deeper, like the app does
    for (let i = 0; i < 10; i++) {
        console.log(`Batch ${i + 1}: fetching...`);
        const events = await pool.querySync(relays, {
            kinds: [1],
            authors: [pubkey],
            limit: limit,
            until: until
        });

        if (events.length === 0) break;

        for (const event of events) {
            const movie = parseMovieNote(event);
            if (movie) {
                console.log('FOUND MATCH:');
                console.log('Title:', movie.title);
                console.log('Video URL:', movie.videoUrl);
                console.log('Event ID:', movie.id);
                process.exit(0);
            }
        }

        const oldest = events.reduce((min, e) => e.created_at < min ? e.created_at : min, events[0].created_at);
        if (until === oldest) break;
        until = oldest - 1;
    }
    console.log('No match found in recent events.');
    process.exit(1);
}

main();
