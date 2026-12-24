/**
 * Bake the first-person arms of the browser game around one gun.
 *
 * The browser game places the hands with its own code: two-bone arms, and fingers that close until they touch the gun.
 * This tool runs that code without a browser and saves the result as plain triangles in gun space (metres, +Y up, -Z
 * toward the muzzle). Unreal moves the arms together with the gun.
 *
 * Usage (Node.js 22.15+, after `npm install`):
 *   node Tools/bake_arms.mjs ../irontide carbine SourceData/carbine_arms.json
 */
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';
import { openGame } from './browser_game.mjs';

const [source, gun, target] = process.argv.slice(2);
if (!target) throw new Error('usage: bake_arms.mjs <browser game> <weapon id> <output file>');

const { load, read } = openGame(source);
const THREE = await import('three');
const { GLTFLoader } = await import('three/addons/loaders/GLTFLoader.js');
const { MeshoptDecoder } = await import('three/addons/libs/meshopt_decoder.module.js');
const { Viewmodel } = await load('src/weapons/Viewmodel.js');
const { WEAPONS } = await load('src/weapons/definitions.js');

const loader = new GLTFLoader().setMeshoptDecoder(MeshoptDecoder);
const assets = {
  gltf: (path) => loader.parseAsync(read(path), ''),
  texture: async () => new THREE.Texture(), // Only shapes matter here.
};

const view = new Viewmodel({ assets, viewScene: new THREE.Scene(), viewCamera: new THREE.PerspectiveCamera() });
await view.load({ [gun]: WEAPONS[gun] });
if (!view.guns.has(gun)) throw new Error(`the browser game could not load ${gun}`);
view.equip(gun, []);
// Without movement, one frame puts the gun into its hip pose and the hands onto it.
view.update(0, { ads: 0, sprint: false, tactical: false, climbing: false, velocity: null, yaw: 0, pitch: 0, grounded: true, stance: 'stand', phase: null, headBob: 0 });
view.rig.updateMatrixWorld(true);

const toGun = view.gunSpace.matrixWorld.clone().invert();
const result = {};
for (const side of ['right', 'left']) {
  const arm = view[side];
  arm.space.traverse((mesh) => {
    if (!mesh.isSkinnedMesh) return;
    mesh.skeleton.update();
    const { position, uv } = mesh.geometry.attributes;
    const place = toGun.clone().multiply(mesh.matrixWorld), point = new THREE.Vector3(), positions = [];
    for (let i = 0; i < position.count; i += 1) positions.push(...mesh.getVertexPosition(i, point).applyMatrix4(place).toArray());
    const index = Array.from(mesh.geometry.index.array);
    // The left arm is a mirror image, which turns its triangles inside out.
    if (place.determinant() < 0) for (let i = 0; i < index.length; i += 3) [index[i + 1], index[i + 2]] = [index[i + 2], index[i + 1]];
    const uvs = Array.from({ length: uv.count * 2 }, (_, i) => (i % 2 ? uv.getY(i >> 1) : uv.getX(i >> 1)));
    const round = (list, digits) => list.map((v) => Number(v.toFixed(digits)));
    result[side] = { position: round(positions, 6), uv: round(uvs, 5), index };
  });
}
mkdirSync(dirname(target), { recursive: true });
writeFileSync(target, JSON.stringify(result));
