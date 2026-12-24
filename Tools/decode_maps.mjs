/**
 * Unpack the textures of GLB files of the browser game. Called by export_soldier.py, not by hand.
 *
 * Usage: node decode_maps.mjs <folder of the transcoder> <work folder> <GLB file>...
 *
 * Writes <material>_<color|normal|orm>.rgba as raw RGBA, and maps.json with the sizes.
 */
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { openTranscoder } from './transcoder.mjs';

const [transcoder, work, ...files] = process.argv.slice(2);
const transcode = await openTranscoder(transcoder);
const sizes = {};
for (const file of files) {
  const bytes = readFileSync(file), length = bytes.readUInt32LE(12);
  const doc = JSON.parse(bytes.toString('utf8', 20, 20 + length)), blob = bytes.subarray(28 + length);
  for (const material of doc.materials) {
    const { baseColorTexture: color, metallicRoughnessTexture: orm } = material.pbrMetallicRoughness;
    for (const [kind, { index }] of Object.entries({ color, orm, normal: material.normalTexture })) {
      const image = doc.images[doc.textures[index].extensions.KHR_texture_basisu.source];
      const { byteOffset = 0, byteLength } = doc.bufferViews[image.bufferView];
      const name = `${material.name}_${kind}`;
      const { width, height, pixels } = transcode(blob.subarray(byteOffset, byteOffset + byteLength), `${file}: ${name}`);
      writeFileSync(join(work, `${name}.rgba`), pixels);
      sizes[name] = [width, height];
    }
  }
}
writeFileSync(join(work, 'maps.json'), JSON.stringify(sizes));
