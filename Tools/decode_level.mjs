/**
 * Unpack the compressed level files of the browser game. Called by export_level.py, not by hand.
 *
 * Usage: node decode_level.mjs <browser game folder> <work folder> [--geometry] [--textures]
 *
 * --geometry writes each vertex stream and index list of scene.bin as raw bytes, named <batch>.<stream>.
 * --textures writes the largest mip level of each KTX2 file as raw RGBA, and textures.json with the sizes.
 */
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { openTranscoder } from './transcoder.mjs';

/** Bytes per vertex of each stream, as written by level_export.py of the browser game. */
const STRIDES = { pos: 8, nor: 4, uv: 8, uv1: 4, col: 4, lay: 4 };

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
  const transcode = await openTranscoder(join(level, 'basis'));
  const sizes = {};
  for (const file of readdirSync(join(level, 'tex')).filter((name) => name.endsWith('.ktx2'))) {
    const { width, height, pixels } = transcode(readFileSync(join(level, 'tex', file)), file);
    const name = file.replace('.ktx2', '');
    writeFileSync(join(work, `${name}.rgba`), pixels);
    sizes[name] = [width, height];
  }
  writeFileSync(join(work, 'textures.json'), JSON.stringify(sizes));
}

if (options.includes('--geometry')) await geometry();
if (options.includes('--textures')) await textures();
