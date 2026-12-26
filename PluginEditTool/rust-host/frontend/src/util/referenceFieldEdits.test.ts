import { describe, expect, it } from 'vitest';
import { enableParentChange, linkedRefsChange, pairedDoorChange, parseVector, teleportChange } from './referenceFieldEdits';
import { withFlag } from './referenceEdits';
import { type ReferenceDetails, type ReferenceScriptNode, type ReferenceScriptProperty } from '../panels/cell/references/referenceDetails';
import { activateParentsGroups, extraDataGroups, fieldsChange, lightGroups, mapMarkerGroups, patrolGroups, placementGroups, roomGroups, scalarGroup, storedActivateParents, storedExtraData, storedLight, storedMapMarker, storedPatrols, storedRoom, zoneGroups } from './referenceFieldGroups';
import { arrayAppendChange, arrayRemoveChange, isScriptTree, scriptArrays, scriptLeafChange, scriptTreeLeaves, scriptValueChange, scriptValueKind, storedScriptValue } from './referenceScriptValues';

describe('_e', () => {
  describe('enableParentChange', () => {
    it('reports no change for the stored value', () => {
      expect(enableParentChange({ parent: 'A', flags: 1 }, { parent: 'A', flags: 1 })).toBeUndefined();
      expect(enableParentChange({ parent: null, flags: 0 }, { parent: null, flags: 2 })).toBeUndefined();
    });

    it('clears the parent with null and sets a new one with flags', () => {
      expect(enableParentChange({ parent: 'A', flags: 1 }, { parent: null, flags: 1 })).toBeNull();
      expect(enableParentChange({ parent: 'A', flags: 1 }, { parent: 'A', flags: 3 })).toEqual({ parent: 'A', flags: 3 });
    });

    it('keeps unknown flag bits when one named bit toggles', () => {
      expect(withFlag(0x84, 0, true)).toBe(0x85);
      expect(withFlag(0x85, 0, false)).toBe(0x84);
    });
  });

  describe('linkedRefsChange', () => {
    const a = { keyword: 'K1', reference: 'R1' };

    it('is undefined for an identical list and for an incomplete one', () => {
      expect(linkedRefsChange([a], [{ ...a }])).toBeUndefined();
      expect(linkedRefsChange([a], [a, { keyword: null, reference: null }])).toBeUndefined();
    });

    it('adds, removes and edits entries as a whole list', () => {
      expect(linkedRefsChange([a], [a, { keyword: null, reference: 'R2' }])).toEqual([a, { keyword: null, reference: 'R2' }]);
      expect(linkedRefsChange([a], [])).toEqual([]);
      expect(linkedRefsChange([a], [{ keyword: 'K2', reference: 'R1' }])).toEqual([{ keyword: 'K2', reference: 'R1' }]);
    });
  });

  describe('teleportChange', () => {
    const stored = { door: 'D1', position: [1, 2, 3], rotation: [0, 0, 90], flags: 0, interior: null };

    it('is undefined when nothing differs', () => {
      expect(teleportChange(stored, { ...stored, position: [1, 2, 3] })).toBeUndefined();
    });

    it('sends flags and interior only when they changed', () => {
      expect(teleportChange(stored, { ...stored, position: [4, 2, 3] })).toEqual({
        door: 'D1', position: { x: 4, y: 2, z: 3 }, rotation: { x: 0, y: 0, z: 90 },
      });
      expect(teleportChange(stored, { ...stored, flags: 2, interior: 'C1' })).toEqual({
        door: 'D1', position: { x: 1, y: 2, z: 3 }, rotation: { x: 0, y: 0, z: 90 }, flags: 2, transitionInterior: 'C1',
      });
    });
  });

  describe('pairedDoorChange', () => {
    it('points the paired door at this reference and keeps its own destination', () => {
      expect(pairedDoorChange('ME', { door: 'OLD', position: [1, 2, 3], rotation: [4, 5, 6] })).toEqual({
        door: 'ME', position: { x: 1, y: 2, z: 3 }, rotation: { x: 4, y: 5, z: 6 },
      });
    });

    it('skips a paired door that already points here', () => {
      expect(pairedDoorChange('ME', { door: 'ME', position: [0, 0, 0], rotation: [0, 0, 0] })).toBeUndefined();
    });

    it('lands a door without teleport data at this reference, and skips it with no landing', () => {
      expect(pairedDoorChange('ME', null, { position: [1, 2, 3], rotation: [0, 0, 9] })).toEqual({
        door: 'ME', position: { x: 1, y: 2, z: 3 }, rotation: { x: 0, y: 0, z: 9 },
      });
      expect(pairedDoorChange('ME', null)).toBeUndefined();
    });
  });

  describe('parseVector', () => {
    it('parses numbers and rejects blanks and text', () => {
      expect(parseVector(['1', ' 2.5 ', '-3'])).toEqual([1, 2.5, -3]);
      expect(parseVector(['1', '', '3'])).toBeNull();
      expect(parseVector(['1', 'x', '3'])).toBeNull();
    });
  });
});

describe('_g', () => {
  const link = (formKey: string) => ({ formKey, editorId: null, signature: null });
  const details = (patch: Partial<ReferenceDetails>) => patch as ReferenceDetails;

  describe('fieldsChange', () => {
    it('returns only the groups that differ and maps an empty group to null', () => {
      expect(fieldsChange({ count: [['XCNT', 1]] }, { count: [['XCNT', 1]], health: [] })).toBeUndefined();
      expect(fieldsChange({ count: [['XCNT', 1]] }, { count: [] })).toEqual({ fields: { count: null } });
      expect(fieldsChange({}, { count: [['XCNT', 2]], health: [] })).toEqual({ fields: { count: [['XCNT', 2]] } });
    });
  });

  describe('scalarGroup', () => {
    it('parses by kind and treats blank as absent', () => {
      expect(scalarGroup('XCNT', '', 'int')).toEqual([]);
      expect(scalarGroup('XCNT', '-3', 'int')).toEqual([['XCNT', -3]]);
      expect(scalarGroup('XHLT', '-1', 'uint')).toBeNull();
      expect(scalarGroup('XCNT', '1.5', 'int')).toBeNull();
      expect(scalarGroup('XHTW', '0.5', 'float')).toEqual([['XHTW', 0.5]]);
      expect(scalarGroup('XHLT', '4294967296', 'uint')).toBeNull();
    });
  });

  describe('extra data', () => {
    it('round-trips the stored values and rejects bad text', () => {
      const d = details({ count: 4, health: 50, headTrackingWeight: 0.5, actionFlags: 3 });
      const stored = extraDataGroups(storedExtraData(d));
      expect(stored).toEqual({
        count: [['XCNT', 4]], health: [['XHLT', 50]], headTracking: [['XHTW', 0.5]], actionFlags: [['XACT', 3]],
      });
      expect(extraDataGroups({ ...storedExtraData(d), health: 'x' })).toBeNull();
      expect(extraDataGroups({ ...storedExtraData(d), actionFlags: null })?.actionFlags).toEqual([]);
    });
  });

  describe('zone and placement', () => {
    it('writes the level modifier and links', () => {
      expect(zoneGroups({ levelModifier: '2', encounterZone: '000800:A.esm' })).toEqual({
        levelModifier: [['XLCM', 2]], encounterZone: [['XEZN', '000800:A.esm']],
      });
      expect(placementGroups({ emittance: null, locationTypes: ['000801:A.esm', '000802:A.esm'] })).toEqual({
        emittance: [], locationRefTypes: [['XLRT', '000801:A.esm', '000802:A.esm']],
      });
      expect(placementGroups({ emittance: null, locationTypes: [null] })).toBeNull();
    });
  });

  describe('room', () => {
    it('builds the room run with the low flag bits and one XPOD of pairs', () => {
      const d = details({
        multibound: link('000810:A.esm'), multiboundPrimitive: true,
        room: { linkedRoomCount: 1, flags: 0xC1, lightingTemplate: link('000811:A.esm'), imageSpace: null, linkedRooms: [link('000812:A.esm')] },
        portals: [{ origin: link('000813:A.esm'), destination: link('000814:A.esm') }],
      });
      expect(roomGroups(storedRoom(d))).toEqual({
        multibound: [['XMBR', '000810:A.esm']],
        multiboundPrimitive: [['XMBP']],
        room: [['XRMR', 0, 1], ['LNAM', '000811:A.esm'], ['XLRM', '000812:A.esm']],
        portals: [['XPOD', '000813:A.esm', '000814:A.esm']],
      });
      expect(roomGroups({ ...storedRoom(d), hasRoom: false })?.room).toEqual([]);
    });

    it('refuses a portal whose origin or destination is not picked', () => {
      const stored = storedRoom(details({}));
      expect(roomGroups({ ...stored, portals: [{ origin: null, destination: null }] })).toBeNull();
      expect(roomGroups({ ...stored, portals: [{ origin: '000813:A.esm', destination: null }] })).toBeNull();
      expect(roomGroups({ ...stored, portals: [{ origin: null, destination: '000814:A.esm' }] })).toBeNull();
    });
  });

  describe('light', () => {
    it('keeps the optional XLIG tail and refuses a gap', () => {
      const d = details({ radius: 2, lightData: { fov: 1, fade: 2, endDistanceCap: 3, shadowDepthBias: 4, nearClip: null, volumetricIntensity: null }, alpha: { cutoff: 5, base: 6 } });
      expect(lightGroups(storedLight(d))).toEqual({ radius: [['XRDS', 2]], lightData: [['XLIG', 1, 2, 3, 4]], alpha: [['XALP', 5, 6]] });
      const gap = storedLight(d);
      gap.light[5] = '1';
      expect(lightGroups(gap)).toBeNull();
      expect(lightGroups({ ...storedLight(d), alpha: ['256', '1'] })).toBeNull();
    });
  });

  describe('patrol', () => {
    it('builds one run per patrol and decodes a stored subtype', () => {
      const d = details({
        patrols: [{
          idleTime: 2, idle: link('000820:A.esm'), topic: link('000821:A.esm'),
          topics: [{ type: 1, topic: null, subtype: 0x44434241 }, { type: 0, topic: link('000822:A.esm'), subtype: null }],
        }],
      });
      const draft = storedPatrols(d);
      expect(draft[0].topics[0].subtype).toBe('ABCD');
      expect(patrolGroups(draft, false)).toEqual({
        patrol: [['XPRD', 2], ['XPPA'], ['INAM', '000820:A.esm'], ['PDTO', 1, 'ABCD'], ['PDTO', 0, '000822:A.esm']],
      });
      expect(patrolGroups(draft, true)?.patrol.at(-1)).toEqual(['TNAM', '000821:A.esm']);
      draft[0].topics[0].subtype = 'AB';
      expect(patrolGroups(draft, false)).toBeNull();
      draft[0].topics[0].subtype = 'ABCD';
      draft[0].topics[1].topic = null;
      expect(patrolGroups(draft, false)).toBeNull();
    });

    it('ends a patrol with no topic data by an empty PDTO unless a topic closes it', () => {
      const d = details({
        patrols: [{ idleTime: 1, idle: null, topic: link('000821:A.esm'), topics: [{ type: 0, topic: null, subtype: null }] }],
      });
      expect(patrolGroups(storedPatrols(d), false)).toEqual({ patrol: [['XPRD', 1], ['XPPA'], ['PDTO', 0, null]] });
      expect(patrolGroups(storedPatrols(d), true)).toEqual({ patrol: [['XPRD', 1], ['XPPA'], ['TNAM', '000821:A.esm']] });
    });
  });

  describe('activate parents', () => {
    it('writes the flags byte and one XAPR per parent', () => {
      const d = details({ activateParents: { flags: 1, parents: [{ reference: link('000830:A.esm'), delay: 0.5 }] } });
      expect(activateParentsGroups(storedActivateParents(d))).toEqual({
        activateParentFlags: [['XAPD', 1]], activateParents: [['XAPR', '000830:A.esm', 0.5]],
      });
      const bad = storedActivateParents(d);
      bad.parents[0].delay = 'x';
      expect(activateParentsGroups(bad)).toBeNull();
    });
  });

  describe('map marker', () => {
    it('writes the four-subrecord run and keeps a localized string id', () => {
      const d = details({ mapMarker: { flags: 3, name: 'Home', nameStringId: null, type: 12 } });
      expect(mapMarkerGroups(storedMapMarker(d))).toEqual({ mapMarker: [['XMRK'], ['FNAM', 3], ['FULL', 'Home'], ['TNAM', 12]] });
      const localized = storedMapMarker(details({ mapMarker: { flags: 1, name: null, nameStringId: 77, type: 0 } }));
      expect(mapMarkerGroups(localized)?.mapMarker[2]).toEqual(['FULL', 77]);
      expect(mapMarkerGroups({ ...localized, present: false })).toEqual({ mapMarker: [] });
      expect(mapMarkerGroups({ ...localized, type: '300' })).toBeNull();
    });
  });
});

describe('_s', () => {
  const prop = (patch: Partial<ReferenceScriptProperty>): ReferenceScriptProperty => ({
    name: 'P', type: 3, typeName: 'Int', flags: 1, elementCount: null, value: 5, elements: null, undecoded: false, ...patch,
  });

  describe('scriptValueKind', () => {
    it('offers scalars and their arrays but not structs, variables or undecoded properties', () => {
      expect(scriptValueKind(prop({ type: 1 }))).toBe('object');
      expect(scriptValueKind(prop({ type: 15 }))).toBe('bool');
      expect(scriptValueKind(prop({ type: 6 }))).toBeNull();
      expect(scriptValueKind(prop({ type: 17 }))).toBeNull();
      expect(scriptValueKind(prop({ undecoded: true }))).toBeNull();
      expect(scriptValueKind(prop({ flags: 3 }))).toBeNull();
    });
  });

  describe('scriptValueChange', () => {
    it('sends a changed int and rejects unchanged or invalid text', () => {
      expect(scriptValueChange(1, 2, prop({}), null, '7')).toEqual({ script: 1, property: 2, kind: 'int', value: 7 });
      expect(scriptValueChange(1, 2, prop({}), null, '5')).toBeNull();
      expect(scriptValueChange(1, 2, prop({}), null, '1.5')).toBeNull();
      expect(scriptValueChange(1, 2, prop({}), null, '')).toBeNull();
      expect(scriptValueChange(1, 2, prop({}), null, '2147483648')).toBeNull();
    });

    it('addresses an array element and compares against that element', () => {
      const p = prop({ type: 14, value: null, elements: [1.5, 2.5] });
      expect(scriptValueChange(0, 3, p, 1, '2.5')).toBeNull();
      expect(scriptValueChange(0, 3, p, 1, '9')).toEqual({ script: 0, property: 3, element: 1, kind: 'float', value: 9 });
    });

    it('handles strings, bools and objects, keeping the stored alias', () => {
      expect(scriptValueChange(0, 0, prop({ type: 2, value: 'a' }), null, 'b')?.value).toBe('b');
      expect(scriptValueChange(0, 0, prop({ type: 2, value: 'a' }), null, 'a')).toBeNull();
      expect(scriptValueChange(0, 0, prop({ type: 5, value: false }), null, true)).toMatchObject({ kind: 'bool', value: true });
      const object = prop({ type: 1, value: { object: { formKey: '000001:A.esm' }, alias: 4 } });
      expect(storedScriptValue('object', object.value)).toBe('000001:A.esm');
      expect(scriptValueChange(0, 0, object, null, '000002:A.esm')).toEqual({
        script: 0, property: 0, kind: 'object', value: '000002:A.esm', alias: 4,
      });
      expect(scriptValueChange(0, 0, object, null, '')).toMatchObject({ value: '', alias: 4 });
    });
  });

  const node = (name: string, type: number, value: unknown = null, children: ReferenceScriptNode[] = []): ReferenceScriptNode => (
    { name, type, typeName: String(type), flags: 1, value, children }
  );

  const structRows = prop({
    name: 'Rows', type: 17, value: null, elements: null, undecoded: true,
    tree: node('', 17, null, [
      node('', 7, null, [node('Weight', 4, 1.5), node('Ids', 13, null, [node('', 3, 10), node('', 3, 20)])]),
      node('', 7, null, [node('Weight', 4, 2.5), node('Ids', 13, null, [])]),
    ]),
  });

  describe('struct trees', () => {
    it('lists every scalar leaf with its child-index path and skips empty arrays', () => {
      expect(isScriptTree(structRows)).toBe(true);
      expect(scriptTreeLeaves(structRows).map((leaf) => [leaf.label, leaf.path])).toEqual([
        ['Rows[0].Weight', [0, 0]], ['Rows[0].Ids[0]', [0, 1, 0]], ['Rows[0].Ids[1]', [0, 1, 1]], ['Rows[1].Weight', [1, 0]],
      ]);
      expect(scriptValueKind(structRows)).toBeNull();
    });

    it('sends the path of a changed leaf and nothing for an unchanged one', () => {
      const leaves = scriptTreeLeaves(structRows);
      expect(scriptLeafChange(1, 2, leaves[2], '99')).toEqual({ script: 1, property: 2, path: [0, 1, 1], kind: 'int', value: 99 });
      expect(scriptLeafChange(1, 2, leaves[2], '20')).toBeNull();
      expect(scriptLeafChange(1, 2, leaves[3], 'x')).toBeNull();
    });

    it('does not offer removed members', () => {
      const removed = prop({ type: 7, tree: node('', 7, null, [{ ...node('Gone', 3, 1), flags: 3 }]) });
      expect(scriptTreeLeaves(removed)).toEqual([]);
    });
  });

  describe('script arrays', () => {
    it('finds the property array, nested arrays and struct arrays with their paths', () => {
      expect(scriptArrays(prop({ type: 13, value: null, elements: [1, 2] }))).toEqual([{ path: [], label: 'P', type: 13, count: 2 }]);
      expect(scriptArrays(prop({ type: 6, undecoded: true, value: null }))).toEqual([]);
      expect(scriptArrays(structRows).map((a) => [a.label, a.path, a.type, a.count])).toEqual([
        ['Rows', [], 17, 2], ['Rows[0].Ids', [0, 1], 13, 2], ['Rows[1].Ids', [1, 1], 13, 0],
      ]);
    });

    it('builds remove and append changes and refuses bad ones', () => {
      const ids = scriptArrays(structRows)[1];
      expect(arrayRemoveChange(1, 2, ids, 1)).toEqual({ script: 1, property: 2, op: 'remove', index: 1, path: [0, 1] });
      expect(arrayRemoveChange(1, 2, ids, 2)).toBeNull();
      expect(arrayAppendChange(1, 2, ids, '5')).toEqual({ script: 1, property: 2, op: 'append', path: [0, 1], kind: 'int', value: 5 });
      expect(arrayAppendChange(1, 2, ids, '')).toBeNull();
      const rows = scriptArrays(structRows)[0];
      expect(arrayAppendChange(1, 2, rows, '')).toEqual({ script: 1, property: 2, op: 'append' });
      expect(arrayAppendChange(1, 2, { ...rows, count: 0 }, '')).toBeNull();
      const members = [{ name: 'X', type: 'Float' }, { name: 'Tag', type: 'String' }];
      expect(arrayAppendChange(1, 2, { ...rows, count: 0 }, '', members)).toEqual({ script: 1, property: 2, op: 'append', members });
      expect(arrayAppendChange(1, 2, { ...rows, count: 0 }, '', [])).toBeNull();
      expect(arrayAppendChange(1, 2, rows, '', members)).toEqual({ script: 1, property: 2, op: 'append' });
      const flat = scriptArrays(prop({ type: 15, value: null, elements: [] }))[0];
      expect(arrayAppendChange(0, 0, flat, false)).toEqual({ script: 0, property: 0, op: 'append', kind: 'bool', value: false });
    });
  });
});
