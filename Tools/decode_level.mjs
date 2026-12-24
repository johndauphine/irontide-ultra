/**
 * Unpack the compressed level files of the browser game. Called by export_level.py, not by hand.
 *
 * Usage: node decode_level.mjs <browser game folder> <work folder> [--geometry] [--textures]
 *
 * --geometry writes each vertex stream and index list of scene.bin as raw bytes, named <batch>.<stream>.
 * --textures writes the largest mip level of each KTX2 file as raw RGBA, and textures.json with the sizes.
 */
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { join, resolve } from 'node:path';

/** Bytes per vertex of each stream, as written by level_export.py of the browser game. */
const STRIDES = { pos: 8, nor: 4, uv: 8, uv1: 4, col: 4, lay: 4 };
/** Basis Universal's number for uncompressed RGBA with 8 bits per channel. */
const RGBA32 = 13;

const [source, work, ...options] = process.argv.slice(2);
const level = resolve(source, 'public/assets/level');
mkdirSync(work, { recursive: true });

/** Decode scene.bin. */
async function geometry() {
  const { MeshoptDecoder } = await import('meshoptimizer/decoder');
  await MeshoptDecoder.ready;
  const bytes = readFileSync(join(level, 'scene.bin'));
  for (const batch of JSON.parse(readFileSync(join(level, 'scene.json'), 'utf8')).batches) {
    for (const [name, stride] of Object.entries(STRIDES)) {
      const [offset, length] = batch.streams[name], out = new Uint8Array(batch.vertices * stride);
      MeshoptDecoder.decodeVertexBuffer(out, batch.vertices, stride, bytes.subarray(offset, offset + length));
      writeFileSync(join(work, `${batch.name}.${name}`), out);
    }
    const out = new Uint8Array(batch.indices * 4);
    MeshoptDecoder.decodeIndexBuffer(out, batch.indices, 4, bytes.subarray(batch.index[0], batch.index[0] + batch.index[1]));
    writeFileSync(join(work, `${batch.name}.index`), out);
  }
}

/** Transcode the KTX2 files with the Basis Universal transcoder that ships with the browser game. */
async function textures() {
  // The transcoder is a CommonJS script inside an ES module package, so require() cannot load it. Wrap it by hand.
  const folder = join(level, 'basis'), script = readFileSync(join(folder, 'basis_transcoder.js'), 'utf8');
  const load = new Function('require', '__dirname', '__filename', `${script}\nreturn BASIS;`);
  const basis = await load(createRequire(import.meta.url), folder, join(folder, 'basis_transcoder.js'))({
    wasmBinary: readFileSync(join(level, 'basis/basis_transcoder.wasm')),
  });
  basis.initializeBasis();
  const sizes = {};
  for (const file of readdirSync(join(level, 'tex')).filter((name) => name.endsWith('.ktx2'))) {
    const ktx = new basis.KTX2File(new Uint8Array(readFileSync(join(level, 'tex', file))));
    if (!ktx.isValid() || !ktx.startTranscoding()) throw new Error(`cannot read ${file}`);
    const { origWidth: width, origHeight: height } = ktx.getImageLevelInfo(0, 0, 0);
    const out = new Uint8Array(ktx.getImageTranscodedSizeInBytes(0, 0, 0, RGBA32));
    if (!ktx.transcodeImage(out, 0, 0, 0, RGBA32, 0, -1, -1)) throw new Error(`cannot transcode ${file}`);
    ktx.close(); ktx.delete();
    const name = file.replace('.ktx2', '');
    writeFileSync(join(work, `${name}.rgba`), out);
    sizes[name] = [width, height];
  }
  writeFileSync(join(work, 'textures.json'), JSON.stringify(sizes));
}

if (options.includes('--geometry')) await geometry();
if (options.includes('--textures')) await textures();
