/** Reads KTX2 textures with the Basis Universal transcoder that ships with the browser game. */
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { join } from 'node:path';

/** Basis Universal's number for uncompressed RGBA with 8 bits per channel. */
const RGBA32 = 13;

/** @param {string} folder holds basis_transcoder.js and .wasm @returns a function from KTX2 bytes to the largest mip level */
export async function openTranscoder(folder) {
  // The transcoder is a CommonJS script inside an ES module package, so require() cannot load it. Wrap it by hand.
  const script = readFileSync(join(folder, 'basis_transcoder.js'), 'utf8');
  const load = new Function('require', '__dirname', '__filename', `${script}\nreturn BASIS;`);
  const basis = await load(createRequire(import.meta.url), folder, join(folder, 'basis_transcoder.js'))({
    wasmBinary: readFileSync(join(folder, 'basis_transcoder.wasm')),
  });
  basis.initializeBasis();
  return (bytes, name) => {
    const ktx = new basis.KTX2File(new Uint8Array(bytes));
    if (!ktx.isValid() || !ktx.startTranscoding()) throw new Error(`cannot read ${name}`);
    const { origWidth: width, origHeight: height } = ktx.getImageLevelInfo(0, 0, 0);
    const pixels = new Uint8Array(ktx.getImageTranscodedSizeInBytes(0, 0, 0, RGBA32));
    if (!ktx.transcodeImage(pixels, 0, 0, 0, RGBA32, 0, -1, -1)) throw new Error(`cannot transcode ${name}`);
    ktx.close(); ktx.delete();
    return { width, height, pixels };
  };
}
