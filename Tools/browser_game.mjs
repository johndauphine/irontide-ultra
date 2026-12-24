/**
 * Run parts of the browser game in Node.js, without a browser or a graphics card.
 *
 * Import this module before anything from the browser game. It finds the game's packages in this folder, because they
 * may not be installed there, and replaces the few browser functions that the game's loaders call. Images stay empty.
 * Needs Node.js 22.15+ and `npm install`.
 */
import { readFileSync } from 'node:fs';
import { registerHooks } from 'node:module';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

/** Stands in for the loader of compressed textures, which needs a graphics card. */
const NO_TEXTURES = `
import { Texture } from 'three';
export class KTX2Loader {
  setTranscoderPath() { return this; } setWorkerLimit() { return this; } detectSupport() { return this; } dispose() {}
  load(url, done) { done(new Texture()); }
}`;

registerHooks({
  resolve(name, context, next) {
    if (name === 'three/addons/loaders/KTX2Loader.js') return { url: import.meta.resolve('./ktx2-stand-in.mjs'), format: 'module', shortCircuit: true };
    return /^[./]|^(node|file|data):/.test(name) ? next(name, context) : next(name, { ...context, parentURL: import.meta.url });
  },
  load: (url, context, next) => (url.endsWith('/ktx2-stand-in.mjs') ? { format: 'module', source: NO_TEXTURES, shortCircuit: true } : next(url, context)),
});

// The game paints a few small textures. Nothing here looks at them, so the canvas accepts every call and does nothing.
const pen = new Proxy(() => pen, { get: (_, key) => (key === Symbol.toPrimitive ? () => 0 : pen), set: () => true });
globalThis.self = globalThis;
globalThis.document = { createElement: () => ({ getContext: (kind) => (kind === '2d' ? pen : null) }) };

/** @param {string} source folder of the browser game @returns functions that import its modules and read its assets */
export function openGame(source) {
  const read = (path) => { const bytes = readFileSync(resolve(source, 'public/assets', path)); return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength); };
  return { load: (path) => import(pathToFileURL(resolve(source, path)).href), read };
}
