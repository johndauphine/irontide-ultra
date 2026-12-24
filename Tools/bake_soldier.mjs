/**
 * Bake the movement of a soldier of the browser game.
 *
 * The browser game poses its soldiers with its own code: motion capture for the steps, and calculated arms that hold the
 * gun to the shoulder. This tool runs that code without a browser and records loops. It also unpacks the soldier's gun.
 *
 * All rotations are global, relative to the unrotated rest pose. The soldier looks along -Z, in metres with +Y up.
 *
 * Usage (Node.js 22.15+, after `npm install`):
 *   node Tools/bake_soldier.mjs ../irontide rifleman SourceData/rifleman_motion.json
 */
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';
import { openGame } from './browser_game.mjs';

const [source, type, target] = process.argv.slice(2);
if (!target) throw new Error('usage: bake_soldier.mjs <browser game> <soldier type> <output file>');
const { load, read } = openGame(source);
const THREE = await import('three');
const { SoldierAssets } = await load('src/enemies/SoldierAssets.js');
const { SoldierRig } = await load('src/enemies/SoldierRig.js');
const { GUN_HOLD, TYPES } = await load('src/enemies/types.js');

const FPS = 30;
const WARM_UP = 4;     // Seconds until all smoothed values have settled.
const OVERLAP = 8;     // Frames over which the end of a loop fades into its start.
const IDLE_SECONDS = 3.7; // One breath.

const stats = TYPES[type];
const assets = new SoldierAssets({ assets: { buffer: async (path) => read(path) } });
await assets.load();
const gun = Object.assign(assets.guns[stats.gun], GUN_HOLD[stats.gun]);

/** Each loop: velocity over the ground, and whether the gun is at the shoulder. */
const { combat, sprint } = stats.speed;
const LOOPS = {
  Idle: { velocity: [0, 0], aim: 1 },
  Forward: { velocity: [0, -combat], aim: 1 },
  Backward: { velocity: [0, combat], aim: 1 },
  Left: { velocity: [-combat, 0], aim: 1 },
  Right: { velocity: [combat, 0], aim: 1 },
  Sprint: { velocity: [0, -sprint], aim: 0 },
};

const Y = new THREE.Vector3(0, 1, 0);
const round = (value) => Number(value.toFixed(5));

/** Record one loop. @returns {{seconds: number, frames: object[]}} */
function record({ velocity: [x, z], aim }) {
  const rig = new SoldierRig(assets, stats.look), at = new THREE.Vector3();
  rig.reset(at, 0);
  for (const key of Object.keys(rig.style)) rig.style[key] = key === 'rate' ? 1 : 0; // The average man.
  rig.wantAim = aim; rig.wantSprint = 1 - aim;
  rig.velocity.set(x, 0, z);
  const step = (dt) => { at.addScaledVector(rig.velocity, dt); rig.update(dt, gun); };
  for (let i = 0; i < WARM_UP * 60; i += 1) step(1 / 60);

  const speed = Math.hypot(x, z), seconds = speed > 0 ? rig.strideLength / speed : IDLE_SECONDS;
  const count = Math.round(seconds * FPS), poses = [], turn = new THREE.Quaternion();
  for (let i = 0; i < count + OVERLAP; i += 1) {
    step(seconds / count);
    turn.setFromAxisAngle(Y, rig.hipYaw); // The rig works relative to the hips. The file is relative to the aim.
    const { rotation, position } = rig.skeleton;
    poses.push({
      rotations: [...rotation, rig.gunRotation].map((q) => turn.clone().multiply(q)),
      pelvis: position[0].clone().applyQuaternion(turn), gun: rig.gunPosition.clone().applyQuaternion(turn),
      hand: position[15].clone().applyQuaternion(turn),
    });
  }
  for (let i = 0; i < OVERLAP; i += 1) { // The frames after the end lead into the frames after the start.
    const late = poses[count + i], early = poses[i], t = (i + 0.5) / OVERLAP;
    early.rotations.forEach((q, k) => q.copy(late.rotations[k].clone().slerp(q, t)));
    for (const key of ['pelvis', 'gun', 'hand']) early[key].copy(late[key].clone().lerp(early[key], t));
  }
  return {
    seconds: round(seconds),
    speed: round(speed),
    frames: poses.slice(0, count).map(({ rotations, pelvis, gun: held, hand }) => ({
      rotations: rotations.flatMap((q) => q.toArray().map(round)),
      pelvis: pelvis.toArray().map(round),
      // The gun hangs on the right hand, so store its place relative to the hand.
      gun: held.clone().sub(hand).applyQuaternion(rotations[15].clone().invert()).toArray().map(round),
    })),
  };
}

/** Unpack one part of the gun, with the texture transform of its material applied. */
function unpack(geometry) {
  const { map } = gun.material, { position, normal, uv } = geometry.attributes;
  const list = (attribute, size) => Array.from({ length: attribute.count * size }, (_, i) => attribute.getComponent(Math.floor(i / size), i % size));
  const flat = list(uv, 2).map((value, i) => round(value * (i % 2 ? map.repeat.y : map.repeat.x) + (i % 2 ? map.offset.y : map.offset.x)));
  return { position: list(position, 3).map(round), normal: list(normal, 3).map((v) => Number(v.toFixed(3))), uv: flat, index: Array.from(geometry.index.array) };
}

const { rest } = assets.looks[stats.look];
const result = {
  look: stats.look, gun: stats.gun, muzzle: gun.muzzle.toArray().map(round),
  bones: [...rest.names, 'Gun'],
  loops: Object.fromEntries(Object.entries(LOOPS).map(([name, loop]) => [name, record(loop)])),
  parts: [gun.gun, gun.magazine].filter(Boolean).map(unpack),
};
mkdirSync(dirname(target), { recursive: true });
writeFileSync(target, JSON.stringify(result));
