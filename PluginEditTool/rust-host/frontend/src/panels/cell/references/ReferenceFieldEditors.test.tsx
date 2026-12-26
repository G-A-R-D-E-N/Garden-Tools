import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellEditChanges, CellPairedEdit } from '../../../core/backend';
import type { ReferenceDetails, ReferenceScript } from './referenceDetails';
import type { ReferenceData } from './useReferenceData';
import { AttachScriptEditor, ScriptStructureEditors, ScriptValueEditors } from './ReferenceScriptEditor';
import { ScriptsTab, type ReferenceEditProps as Props } from './ReferencePanel';
import {
  ReferenceActivateParentsEditor, ReferenceExtraDataEditor, ReferenceLightEditor, ReferenceMapMarkerEditor,
  ReferencePatrolEditor, ReferencePlacementEditor, ReferenceRoomEditor, ReferenceSplineEditor, ReferenceZoneEditor,
} from './ReferenceFieldEditors';

vi.mock('../../record/RecordPicker', async () => {
  const { createElement } = await import('react');
  return {
    default: (props: { title: string; onPick: (formKey: string, plugin: string) => void }) =>
      createElement('button', { onClick: () => props.onPick('000820:Base.esm', 'Base.esm') }, `Stub ${props.title}`),
  };
});

afterEach(cleanup);

type OnEdit = (changes: CellEditChanges, also?: CellPairedEdit[]) => Promise<boolean>;
const editWith = () => ({ patchChosen: true, onEdit: vi.fn<OnEdit>(async () => true) });
const link = (formKey: string) => ({ formKey, editorId: null, signature: null });
const button = (name: string) => screen.getByRole('button', { name }) as HTMLButtonElement;
const input = (name: string) => screen.getByLabelText(name) as HTMLInputElement;
const type = (name: string, value: string) => fireEvent.change(input(name), { target: { value } });
const base = (patch: Partial<ReferenceDetails>) => ({ formKey: '000800:Base.esm', signature: 'REFR', ...patch }) as ReferenceDetails;

describe('ReferenceExtraDataEditor', () => {
  it('edits count, health, head tracking and the action flag in one fields change', () => {
    const edit = editWith();
    render(<ReferenceExtraDataEditor details={base({ count: 4, health: null, headTrackingWeight: null, actionFlags: null })} edit={edit} />);
    expect(button('Apply extra data').disabled).toBe(true);
    type('Count', '9');
    type('Health %', '50');
    type('Head-tracking weight', '0.5');
    fireEvent.click(screen.getByLabelText('Has action flag'));
    fireEvent.click(screen.getByLabelText('Open'));
    fireEvent.click(button('Apply extra data'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { count: [['XCNT', 9]], health: [['XHLT', 50]], headTracking: [['XHTW', 0.5]], actionFlags: [['XACT', 4]] },
    });
  });

  it('clears a stored value by blanking it and refuses non-numbers', () => {
    const edit = editWith();
    render(<ReferenceExtraDataEditor details={base({ count: 4, health: 10, headTrackingWeight: null, actionFlags: null })} edit={edit} />);
    type('Health %', 'abc');
    expect(button('Apply extra data').disabled).toBe(true);
    type('Health %', '');
    fireEvent.click(button('Apply extra data'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { health: null } });
  });
});

describe('ReferenceZoneEditor', () => {
  it('sets the level modifier and the encounter zone', () => {
    const edit = editWith();
    render(<ReferenceZoneEditor details={base({ levelModifier: null, encounterZone: null })} edit={edit} />);
    fireEvent.change(screen.getByLabelText('Level modifier'), { target: { value: '2' } });
    fireEvent.click(button('Pick encounter zone'));
    fireEvent.click(button('Stub Encounter zone'));
    fireEvent.click(button('Apply level and zone'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { levelModifier: [['XLCM', 2]], encounterZone: [['XEZN', '000820:Base.esm']] },
    });
  });
});

describe('ReferencePlacementEditor', () => {
  it('sets the emittance and adds and removes location types', () => {
    const edit = editWith();
    render(<ReferencePlacementEditor details={base({ emittance: null, locationReferenceTypes: [link('000801:Base.esm')] })} edit={edit} />);
    fireEvent.click(button('Pick emittance'));
    fireEvent.click(button('Stub Emittance'));
    fireEvent.click(button('Add location type'));
    fireEvent.click(button('Pick location type 2'));
    fireEvent.click(button('Stub Location type'));
    fireEvent.click(button('Apply emittance and location types'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { emittance: [['XEMI', '000820:Base.esm']], locationRefTypes: [['XLRT', '000801:Base.esm', '000820:Base.esm']] },
    });
  });

  it('removes the last location type with null', () => {
    const edit = editWith();
    render(<ReferencePlacementEditor details={base({ emittance: null, locationReferenceTypes: [link('000801:Base.esm')] })} edit={edit} />);
    fireEvent.click(button('Remove location type 1'));
    fireEvent.click(button('Apply emittance and location types'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { locationRefTypes: null } });
  });
});

describe('ReferenceRoomEditor', () => {
  it('adds room data with a linked room and a portal pair', () => {
    const edit = editWith();
    render(<ReferenceRoomEditor details={base({ multibound: null, multiboundPrimitive: false, room: null, portals: [] })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Multibound primitive'));
    fireEvent.click(screen.getByLabelText('Has room data'));
    fireEvent.click(button('Add linked room'));
    fireEvent.click(button('Pick linked room 1'));
    fireEvent.click(button('Stub Linked room'));
    fireEvent.click(button('Add portal'));
    fireEvent.click(button('Pick portal 1 origin'));
    fireEvent.click(button('Stub Portal origin'));
    fireEvent.click(button('Pick portal 1 destination'));
    fireEvent.click(button('Stub Portal destination'));
    fireEvent.click(button('Apply room and portal'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: {
        multiboundPrimitive: [['XMBP']],
        room: [['XRMR', 0, 0], ['XLRM', '000820:Base.esm']],
        portals: [['XPOD', '000820:Base.esm', '000820:Base.esm']],
      },
    });
  });

  it('refuses a linked room that was added but never picked', () => {
    const edit = editWith();
    render(<ReferenceRoomEditor details={base({ multibound: null, multiboundPrimitive: false, room: null, portals: [] })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Has room data'));
    fireEvent.click(button('Add linked room'));
    expect(button('Apply room and portal').disabled).toBe(true);
  });
});

describe('ReferenceLightEditor', () => {
  it('edits radius, the light data tail and alpha', () => {
    const edit = editWith();
    const light = { fov: 1, fade: 2, endDistanceCap: 3, shadowDepthBias: 4, nearClip: null, volumetricIntensity: null };
    render(<ReferenceLightEditor details={base({ radius: null, lightData: light, alpha: null })} edit={edit} />);
    type('Radius', '128');
    type('Near clip', '0.5');
    fireEvent.click(screen.getByLabelText('Has alpha'));
    type('Alpha cutoff', '10');
    type('Alpha base', '20');
    fireEvent.click(button('Apply light'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { radius: [['XRDS', 128]], lightData: [['XLIG', 1, 2, 3, 4, 0.5]], alpha: [['XALP', 10, 20]] },
    });
  });

  it('refuses a volumetric value without a near clip', () => {
    const edit = editWith();
    const light = { fov: 1, fade: 2, endDistanceCap: 3, shadowDepthBias: 4, nearClip: null, volumetricIntensity: null };
    render(<ReferenceLightEditor details={base({ radius: null, lightData: light, alpha: null })} edit={edit} />);
    type('Volumetric intensity', '1');
    expect(button('Apply light').disabled).toBe(true);
  });
});

describe('ReferencePatrolEditor', () => {
  const stored = base({
    patrols: [{ idleTime: 2, idle: link('000821:Base.esm'), topic: null, topics: [{ type: 1, topic: null, subtype: 0x44434241 }] }],
  });

  it('edits the subtype and adds a patrol', () => {
    const edit = editWith();
    render(<ReferencePatrolEditor details={stored} edit={edit} />);
    type('Patrol 1 topic data 1 subtype', 'WXYZ');
    fireEvent.click(button('Add patrol'));
    type('Patrol 2 idle time', '1.5');
    fireEvent.click(button('Apply patrols'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { patrol: [['XPRD', 2], ['XPPA'], ['INAM', '000821:Base.esm'], ['PDTO', 1, 'WXYZ'], ['XPRD', 1.5], ['XPPA'], ['PDTO', 0, null]] },
    });
  });

  it('refuses a subtype that is not four characters and removes every patrol with null', () => {
    const edit = editWith();
    render(<ReferencePatrolEditor details={stored} edit={edit} />);
    type('Patrol 1 topic data 1 subtype', 'AB');
    expect(button('Apply patrols').disabled).toBe(true);
    fireEvent.click(button('Remove patrol 1'));
    fireEvent.click(button('Apply patrols'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { patrol: null } });
  });

  it('offers the patrol topic only on a placed actor', () => {
    const { rerender } = render(<ReferencePatrolEditor details={stored} edit={editWith()} />);
    expect(screen.queryByLabelText('Patrol 1 topic')).toBeNull();
    rerender(<ReferencePatrolEditor details={{ ...stored, signature: 'ACHR' }} edit={editWith()} />);
    expect(screen.getByRole('button', { name: 'Pick patrol 1 topic' })).toBeTruthy();
  });
});

describe('ReferenceActivateParentsEditor', () => {
  it('sets the flag byte and edits a parent delay', () => {
    const edit = editWith();
    render(<ReferenceActivateParentsEditor details={base({ activateParents: { flags: 0, parents: [{ reference: link('000830:Base.esm'), delay: 0 }] } })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Parent activate only'));
    type('Parent 1 delay', '2.5');
    fireEvent.click(button('Apply activate parents'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { activateParentFlags: [['XAPD', 1]], activateParents: [['XAPR', '000830:Base.esm', 2.5]] },
    });
  });
});

describe('ReferenceSplineEditor', () => {
  const spline = { slack: 0.5, thickness: 3, halfExtents: { x: 64, y: 0, z: -8 }, windDetachedEnd: null };

  it('changes slack, a half extent and the wind flag in one XBSD and refuses negative slack', () => {
    const edit = editWith();
    render(<ReferenceSplineEditor details={base({ spline })} edit={edit} />);
    expect(button('Apply spline').disabled).toBe(true);
    type('Slack', '-1');
    expect(button('Apply spline').disabled).toBe(true);
    type('Slack', '0.2');
    type('Half extent Z', '-16');
    fireEvent.click(screen.getByLabelText('Wind detached end'));
    fireEvent.click(button('Apply spline'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { spline: [['XBSD', 0.2, 3, 64, 0, -16, 1]] } });
  });

  it('removes the spline data with null', () => {
    const edit = editWith();
    render(<ReferenceSplineEditor details={base({ spline })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Has spline data'));
    fireEvent.click(button('Apply spline'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { spline: null } });
  });
});

describe('ReferenceMapMarkerEditor', () => {
  it('adds a marker with flags, name and type', () => {
    const edit = editWith();
    render(<ReferenceMapMarkerEditor details={base({ mapMarker: null })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Has map marker'));
    fireEvent.click(screen.getByLabelText('Visible'));
    type('Marker name', 'Home');
    type('Marker type', '12');
    fireEvent.click(button('Apply map marker'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      fields: { mapMarker: [['XMRK'], ['FNAM', 1], ['FULL', 'Home'], ['TNAM', 12]] },
    });
  });

  it('keeps a localized name id and removes the marker with null', () => {
    const edit = editWith();
    render(<ReferenceMapMarkerEditor details={base({ mapMarker: { flags: 1, name: null, nameStringId: 77, type: 3 } })} edit={edit} />);
    expect(screen.queryByLabelText('Marker name')).toBeNull();
    fireEvent.click(screen.getByLabelText('Has map marker'));
    fireEvent.click(button('Apply map marker'));
    expect(edit.onEdit).toHaveBeenCalledWith({ fields: { mapMarker: null } });
  });

  it('keeps the localized id on other edits and lets a typed name replace it', async () => {
    const edit = editWith();
    render(<ReferenceMapMarkerEditor details={base({ mapMarker: { flags: 1, name: null, nameStringId: 77, type: 3 } })} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Can travel to'));
    fireEvent.click(button('Apply map marker'));
    expect(edit.onEdit).toHaveBeenLastCalledWith({
      fields: { mapMarker: [['XMRK'], ['FNAM', 3], ['FULL', 77], ['TNAM', 3]] },
    });
    await waitFor(() => expect(button('Type a new name').disabled).toBe(false));
    fireEvent.click(button('Type a new name'));
    type('Marker name', 'Sanctuary');
    fireEvent.click(button('Apply map marker'));
    expect(edit.onEdit).toHaveBeenLastCalledWith({
      fields: { mapMarker: [['XMRK'], ['FNAM', 3], ['FULL', 'Sanctuary'], ['TNAM', 3]] },
    });
  });
});

const script = {
  name: 'S', flags: 0, parent: null, declared: [], declaredError: null,
  properties: [
    { name: 'Count', type: 3, typeName: 'Int', flags: 1, elementCount: null, value: 5, elements: null, undecoded: false },
    { name: 'Names', type: 12, typeName: 'String[]', flags: 1, elementCount: 2, value: null, elements: ['a', 'b'], undecoded: false },
    { name: 'Var', type: 6, typeName: 'Variable', flags: 1, elementCount: null, value: null, elements: null, undecoded: true },
    {
      name: 'Pair', type: 7, typeName: 'Struct', flags: 1, elementCount: 2, value: null, elements: null, undecoded: true,
      tree: {
        name: '', type: 7, typeName: 'Struct', flags: 1, value: null, children: [
          { name: 'Weight', type: 4, typeName: 'Float', flags: 1, value: 1.5, children: [] },
          { name: 'Ids', type: 13, typeName: 'Int[]', flags: 1, value: null, children: [
            { name: '', type: 3, typeName: 'Int', flags: 1, value: 4, children: [] },
          ] },
        ],
      },
    },
  ],
} as ReferenceScript;

describe('ScriptValueEditors', () => {
  it('applies one changed scalar and one array element, skipping unsupported properties', async () => {
    const onEdit = vi.fn().mockResolvedValue(true);
    const edit = { patchChosen: true, onEdit } as unknown as Props;
    render(<ScriptValueEditors scriptIndex={2} script={script} edit={edit} />);
    expect(screen.queryByLabelText('Var')).toBeNull();
    expect((screen.getByRole('button', { name: 'Apply Count' }) as HTMLButtonElement).disabled).toBe(true);

    fireEvent.change(screen.getByLabelText('Count'), { target: { value: '9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply Count' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptValues: [{ script: 2, property: 0, kind: 'int', value: 9 }] }));

    fireEvent.change(screen.getByLabelText('Names[1]'), { target: { value: 'z' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply Names[1]' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptValues: [{ script: 2, property: 1, element: 1, kind: 'string', value: 'z' }] }));

    fireEvent.change(screen.getByLabelText('Pair.Ids[0]'), { target: { value: '8' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply Pair.Ids[0]' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptValues: [{ script: 2, property: 3, path: [1, 0], kind: 'int', value: 8 }] }));
    expect(screen.getByLabelText('Pair.Weight')).toBeTruthy();
  });

  it('resizes a plain array and a nested array inside a struct', async () => {
    const onEdit = vi.fn().mockResolvedValue(true);
    const edit = { patchChosen: true, onEdit } as unknown as Props;
    render(<ScriptValueEditors scriptIndex={2} script={script} edit={edit} />);

    fireEvent.click(screen.getByRole('button', { name: 'Remove Names[0]' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptArrays: [{ script: 2, property: 1, op: 'remove', index: 0 }] }));

    expect((screen.getByRole('button', { name: 'Add Names element' }) as HTMLButtonElement).disabled).toBe(false);
    fireEvent.change(screen.getByLabelText('New Names element'), { target: { value: 'c' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add Names element' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptArrays: [{ script: 2, property: 1, op: 'append', kind: 'string', value: 'c' }] }));

    fireEvent.change(screen.getByLabelText('New Pair.Ids element'), { target: { value: '12' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add Pair.Ids element' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptArrays: [{ script: 2, property: 3, path: [1], op: 'append', kind: 'int', value: 12 }] }));
    fireEvent.click(screen.getByRole('button', { name: 'Remove Pair.Ids[0]' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptArrays: [{ script: 2, property: 3, path: [1], op: 'remove', index: 0 }] }));
  });

  it('grows an empty struct array with a blank struct built from the declared members', async () => {
    const onEdit = vi.fn().mockResolvedValue(true);
    const edit = { patchChosen: true, onEdit } as unknown as Props;
    const members = [{ name: 'X', type: 'Float' }, { name: 'Tag', type: 'String' }];
    const withRows = {
      ...script,
      declared: [{ name: 'Rows', type: 'S#Row[]', auto: true, conditional: false, readOnly: false, default: null, status: 'stored', declaredBy: 'S', structMembers: members }],
      properties: [{
        name: 'Rows', type: 17, typeName: 'Struct[]', flags: 1, elementCount: 0, value: null, elements: null, undecoded: true,
        tree: { name: '', type: 17, typeName: 'Struct[]', flags: 1, value: null, children: [] },
      }],
    } as ReferenceScript;
    render(<ScriptValueEditors scriptIndex={0} script={withRows} edit={edit} />);
    fireEvent.click(screen.getByRole('button', { name: 'Add Rows struct' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptArrays: [{ script: 0, property: 0, op: 'append', members }] }));
  });

  it('adds a declared property, removes a stored one and removes the script', async () => {
    const onEdit = vi.fn().mockResolvedValue(true);
    const edit = { patchChosen: true, onEdit } as unknown as Props;
    const members = [{ name: 'X', type: 'Float' }];
    const declared = (name: string, type: string, status: 'stored' | 'default', structMembers?: typeof members) =>
      ({ name, type, auto: true, conditional: false, readOnly: false, default: null, status, declaredBy: 'S', structMembers });
    const withDeclared = {
      ...script,
      declared: [declared('Count', 'Int', 'stored'), declared('Target', 'ObjectReference', 'default'), declared('Spot', 'S#Point', 'default', members), declared('Any', 'Var', 'default')],
    } as ReferenceScript;
    render(<ScriptStructureEditors scriptIndex={1} script={withDeclared} edit={edit} />);
    expect(screen.queryByRole('button', { name: 'Add property Count' })).toBeNull();
    expect(screen.queryByRole('button', { name: 'Add property Any' })).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Add property Target' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptStructure: [{ op: 'addProperty', script: 1, name: 'Target', type: 'ObjectReference' }] }));
    await waitFor(() => expect(button('Add property Spot').disabled).toBe(false));
    fireEvent.click(button('Add property Spot'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptStructure: [{ op: 'addProperty', script: 1, name: 'Spot', type: 'S#Point', members }] }));
    await waitFor(() => expect(button('Remove property Names').disabled).toBe(false));
    fireEvent.click(button('Remove property Names'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptStructure: [{ op: 'removeProperty', script: 1, property: 1 }] }));
    await waitFor(() => expect(button('Remove script S').disabled).toBe(false));
    fireEvent.click(button('Remove script S'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptStructure: [{ op: 'removeScript', script: 1 }] }));
  });

  it('attaches a script by name and refuses names Papyrus would not accept', async () => {
    const onEdit = vi.fn().mockResolvedValue(true);
    render(<AttachScriptEditor edit={{ patchChosen: true, onEdit } as unknown as Props} />);
    expect(button('Attach script').disabled).toBe(true);
    type('Script name', 'bad name');
    expect(button('Attach script').disabled).toBe(true);
    type('Script name', ' MyMod:DoorScript ');
    fireEvent.click(button('Attach script'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ scriptStructure: [{ op: 'addScript', name: 'MyMod:DoorScript' }] }));
    await waitFor(() => expect(input('Script name').value).toBe(''));
  });

  it('offers editors on the reference set only once a patch is chosen', () => {
    const set = { version: 5, objectFormat: 2, unsupported: false, fragmentBytes: 0, scripts: [script] };
    const data = { loading: false, error: null, details: { scripts: set, baseScripts: set } } as unknown as ReferenceData;
    const view = (patchChosen: boolean) => (
      <ScriptsTab data={data} edit={{ patchChosen, onEdit: vi.fn() } as unknown as Props} />
    );
    const { rerender } = render(view(false));
    expect(screen.queryByLabelText('Count')).toBeNull();
    rerender(view(true));
    expect(screen.getAllByLabelText('Count')).toHaveLength(1);
  });
});
