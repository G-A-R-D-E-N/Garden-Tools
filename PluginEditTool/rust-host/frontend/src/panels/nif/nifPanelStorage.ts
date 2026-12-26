import type { NifCollisionShape } from '../../core/backend';

export const LS = (k: string, d: string) => localStorage.getItem('nif.' + k) ?? d;
export const LSB = (k: string, d: boolean) => { const v = localStorage.getItem('nif.' + k); return v === null ? d : v === '1'; };
export const setLS = (k: string, v: string | boolean) => localStorage.setItem('nif.' + k, typeof v === 'boolean' ? (v ? '1' : '0') : v);
const COLLISION_SHAPES: NifCollisionShape[] = ['none', 'box', 'hull', 'mesh'];
export const storedCollision = (): NifCollisionShape => {
  const v = LS('collision', 'none');
  return v === '1' ? 'box' : COLLISION_SHAPES.find(s => s === v) ?? 'none';
};
