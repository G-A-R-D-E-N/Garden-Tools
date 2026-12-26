import { describe, expect, it } from 'vitest';
import { normalizeRpcResult } from './rpcCompat';

describe('hkx behavior editing replies', () => {
  it('hands the authoring and edit replies to their callers as JSON text', () => {
    for (const method of ['ReadBehaviorAuthoring', 'EditBehaviorGraph']) {
      const reply = { ok: true, states: [] };
      expect(normalizeRpcResult('hkx', method, reply, 'hkx', method, []), method).toBe(JSON.stringify(reply));
    }
  });
});
