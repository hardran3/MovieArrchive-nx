/*
 * Runs the real parseMovieNote() from the TypeScript app over the fixtures and
 * writes the result to fixtures/reference.json. The C++ port must match it.
 *
 * The TypeScript file is read, its types are stripped by Bun, then the module
 * level imports and localStorage use are replaced with stubs so the function
 * can run outside the browser.
 */
import { readFileSync, writeFileSync } from "node:fs";

const here = new URL(".", import.meta.url).pathname;
const sourcePath = `${here}../../movie-archive/src/services/nostr.ts`;

const source = readFileSync(sourcePath, "utf8");
const transpiled = new Bun.Transpiler({ loader: "ts" }).transformSync(source);

const stripped = transpiled
    .replace(/^import[^\n]*\n/gm, "")
    .replace(/^export\s+/gm, "")
    .replace(/^\s*export\s+/gm, "");

const prelude = `
const localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} };
const SimplePool = class { ensureRelay() { return Promise.resolve(); } };
const nip19 = { decode: () => ({ data: "" }) };
`;

const factory = new Function(`${prelude}\n${stripped}\nreturn { parseMovieNote, nostrService };`) as () => {
    parseMovieNote: (event: any) => any;
    nostrService: { getBolt11Amount: (invoice: string) => number };
};
const { parseMovieNote, nostrService } = factory();

const fixtures = JSON.parse(readFileSync(`${here}fixtures/events.json`, "utf8"));

const results = fixtures.events.map((event: any, index: number) => {
    let movie = null;
    try {
        movie = parseMovieNote(event);
    } catch (error) {
        console.error(`parseMovieNote threw at index ${index}:`, error);
        movie = { __error: String(error) };
    }
    return { index, movie };
});

const parsed = results.filter((r: any) => r.movie && !r.movie.__error).length;
const failed = results.filter((r: any) => r.movie?.__error);
writeFileSync(`${here}fixtures/reference.json`, JSON.stringify(results, null, 1));

console.log(`reference: ${results.length} events, ${parsed} movies, ${failed.length} errors`);

const social = JSON.parse(readFileSync(`${here}fixtures/social.json`, "utf8"));
const invoiceResults = social.invoices.map((invoice: string, index: number) => ({
    index,
    invoice,
    sats: nostrService.getBolt11Amount(invoice),
}));
writeFileSync(`${here}fixtures/reference_social.json`, JSON.stringify(invoiceResults, null, 1));
console.log(`invoice reference: ${invoiceResults.length} entries`);

if (failed.length > 0) process.exit(1);
