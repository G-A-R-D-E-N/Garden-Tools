import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellEditChanges, CellPairedEdit } from '../../../core/backend';
import type { ReferenceDetails } from './referenceDetails';
import { ReferenceEnableParentEditor, ReferenceLinkedRefsEditor, ReferenceTeleportEditor } from './ReferenceLinkEditors';

const details = vi.hoisted(() => ({ load: vi.fn() }));

vi.mock('../../../core/backend', async (importOriginal) => ({
  ...await importOriginal<typeof import('../../../core/backend')>(),
  getCell: () => ({ GetReferenceDetails: details.load }),
}));
vi.mock('../../record/RecordPicker', async () => {
  const { createElement } = await import('react');
  return {
    default: (props: { title: string; onPick: (formKey: string, plugin: string) => void }) =>
      createElement('button', { onClick: () => props.onPick('000820:Base.esm', 'Base.esm') }, `Stub ${props.title}`),
  };
});

afterEach(() => {
  cleanup();
  details.load.mockReset();
});

type OnEdit = (changes: CellEditChanges, also?: CellPairedEdit[]) => Promise<boolean>;

function editWith() {
  return { patchChosen: true, onEdit: vi.fn<OnEdit>(async () => true) };
}

const link = (formKey: string) => ({ formKey, editorId: null, signature: null });
const reply = (value: object) => JSON.stringify(value);
const button = (name: string) => screen.getByRole('button', { name }) as HTMLButtonElement;

describe('ReferenceEnableParentEditor', () => {
  const stored = { reference: link('000810:Base.esm'), flags: 0, setOppositeToParent: false, popIn: false };

  it('keeps Apply disabled until something changes', () => {
    render(<ReferenceEnableParentEditor enableParent={stored} edit={editWith()} />);
    expect(button('Apply enable parent').disabled).toBe(true);
  });

  it('sets the opposite and pop-in flags and keeps the parent', () => {
    const edit = editWith();
    render(<ReferenceEnableParentEditor enableParent={stored} edit={edit} />);
    fireEvent.click(screen.getByLabelText('Set enable state to opposite of parent'));
    fireEvent.click(screen.getByLabelText('Pop in'));
    fireEvent.click(button('Apply enable parent'));
    expect(edit.onEdit).toHaveBeenCalledWith({ enableParent: { parent: '000810:Base.esm', flags: 3 } });
  });

  it('adds a parent from the picker when none is stored', () => {
    const edit = editWith();
    render(<ReferenceEnableParentEditor enableParent={null} edit={edit} />);
    fireEvent.click(button('Pick parent'));
    fireEvent.click(button('Stub Enable parent'));
    fireEvent.click(button('Apply enable parent'));
    expect(edit.onEdit).toHaveBeenCalledWith({ enableParent: { parent: '000820:Base.esm', flags: 0 } });
  });

  it('clears the parent with null', () => {
    const edit = editWith();
    render(<ReferenceEnableParentEditor enableParent={stored} edit={edit} />);
    fireEvent.click(button('Clear parent'));
    fireEvent.click(button('Apply enable parent'));
    expect(edit.onEdit).toHaveBeenCalledWith({ enableParent: null });
  });
});

describe('ReferenceLinkedRefsEditor', () => {
  const stored = [{ keyword: link('000830:Base.esm'), reference: link('000811:Base.esm') }];

  it('removes a link and sends the remaining list', () => {
    const edit = editWith();
    render(<ReferenceLinkedRefsEditor links={stored} edit={edit} />);
    fireEvent.click(button('Remove link 1'));
    fireEvent.click(button('Apply linked references'));
    expect(edit.onEdit).toHaveBeenCalledWith({ linkedReferences: [] });
  });

  it('blocks Apply for a new link until it has a reference, then adds it', () => {
    const edit = editWith();
    render(<ReferenceLinkedRefsEditor links={stored} edit={edit} />);
    fireEvent.click(button('Add link'));
    expect(screen.getByText('Every link needs a linked reference.')).toBeTruthy();
    expect(button('Apply linked references').disabled).toBe(true);
    fireEvent.click(screen.getAllByRole('button', { name: 'Pick reference' })[1]);
    fireEvent.click(button('Stub Linked reference'));
    fireEvent.click(button('Apply linked references'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      linkedReferences: [
        { keyword: '000830:Base.esm', reference: '000811:Base.esm' },
        { keyword: null, reference: '000820:Base.esm' },
      ],
    });
  });

  it('changes the keyword of an existing link', () => {
    const edit = editWith();
    render(<ReferenceLinkedRefsEditor links={stored} edit={edit} />);
    fireEvent.click(button('Pick keyword'));
    fireEvent.click(button('Stub Link keyword'));
    fireEvent.click(button('Apply linked references'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      linkedReferences: [{ keyword: '000820:Base.esm', reference: '000811:Base.esm' }],
    });
  });
});

describe('ReferenceTeleportEditor', () => {
  const teleport: NonNullable<ReferenceDetails['teleport']> = {
    door: link('000900:Base.esm'),
    position: { x: 1, y: 2, z: 3 },
    rotation: { x: 0, y: 0, z: 90 },
    flags: 0,
    transitionInterior: null,
  };

  it('edits position, flags and interior without touching the door', () => {
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.change(screen.getByLabelText('Position X'), { target: { value: '10' } });
    fireEvent.click(screen.getByLabelText('No load screen'));
    fireEvent.click(button('Pick interior'));
    fireEvent.click(button('Stub Transition interior'));
    fireEvent.click(button('Apply teleport'));
    expect(edit.onEdit).toHaveBeenCalledWith({
      teleport: {
        door: '000900:Base.esm', position: { x: 10, y: 2, z: 3 }, rotation: { x: 0, y: 0, z: 90 },
        flags: 2, transitionInterior: '000820:Base.esm',
      },
    }, []);
  });

  it('rejects a non-numeric position', () => {
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={editWith()} />);
    fireEvent.change(screen.getByLabelText('Rotation Z'), { target: { value: 'abc' } });
    expect(screen.getByText('Position and rotation must be numbers.')).toBeTruthy();
    expect(button('Apply teleport').disabled).toBe(true);
  });

  it('offers to point the new door back and sends the paired edit with it', async () => {
    details.load.mockResolvedValue(reply({
      detailsToken: 'door',
      teleport: { door: '000900:Base.esm', position: { x: 7, y: 8, z: 9 }, rotation: { x: 1, y: 2, z: 3 } },
    }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    const pairBox = await screen.findByLabelText('Point the new door back at this door');
    await waitFor(() => expect((pairBox as HTMLInputElement).disabled).toBe(false));
    fireEvent.click(button('Apply teleport'));
    expect(details.load).toHaveBeenCalledWith('000820:Base.esm');
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit).toHaveBeenCalledWith(
      { teleport: { door: '000820:Base.esm', position: { x: 1, y: 2, z: 3 }, rotation: { x: 0, y: 0, z: 90 } } },
      [{ formKey: '000820:Base.esm', changes: { detailsToken: 'door', teleport: { door: '000801:Base.esm', position: { x: 7, y: 8, z: 9 }, rotation: { x: 1, y: 2, z: 3 } } } }],
    );
  });

  it('skips the paired edit when the user unticks it or the new door has no teleport', async () => {
    details.load.mockResolvedValue(reply({ teleport: null }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    expect(await screen.findByText('The new door has no teleport data, so it cannot be updated.')).toBeTruthy();
    fireEvent.click(button('Apply teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0][1]).toEqual([]);
  });

  it('adds a teleport to a door without one and gives the new door a link that lands here', async () => {
    details.load.mockResolvedValue(reply({ teleport: null, position: { x: 100, y: 200, z: 30 }, rotation: { x: 0, y: 0, z: 90 } }));
    const edit = editWith();
    const landing = { position: [5, 6, 7], rotation: [0, 0, 45] };
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={null} landing={landing} edit={edit} />);
    expect(button('Add teleport').disabled).toBe(true);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    expect(await screen.findByText('The new door has no teleport data yet, so it gets one that lands at this door.')).toBeTruthy();
    fireEvent.click(button('Add teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit).toHaveBeenCalledWith(
      { teleport: { door: '000820:Base.esm', position: { x: 100, y: 200, z: 30 }, rotation: { x: 0, y: 0, z: 90 } } },
      [{ formKey: '000820:Base.esm', changes: { teleport: { door: '000801:Base.esm', position: { x: 5, y: 6, z: 7 }, rotation: { x: 0, y: 0, z: 45 } } } }],
    );
  });

  it('keeps a destination the user typed when the picked door loads', async () => {
    let finish: (value: unknown) => void = () => {};
    details.load.mockReturnValue(new Promise((resolve) => { finish = resolve; }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={null} edit={edit} />);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    fireEvent.change(screen.getByLabelText('Position X'), { target: { value: '9' } });
    finish(reply({ teleport: null, position: { x: 100, y: 200, z: 30 }, rotation: { x: 0, y: 0, z: 90 } }));
    await waitFor(() => expect(button('Add teleport').disabled).toBe(false));
    fireEvent.click(button('Add teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0][0]).toEqual({ teleport: { door: '000820:Base.esm', position: { x: 9, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } } });
  });

  it('sends no paired edit when the new door already points back here', async () => {
    details.load.mockResolvedValue(reply({
      teleport: { door: '000801:Base.esm', position: { x: 7, y: 8, z: 9 }, rotation: { x: 1, y: 2, z: 3 } },
    }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    await waitFor(() => expect(button('Apply teleport').disabled).toBe(false));
    fireEvent.click(button('Apply teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0][1]).toEqual([]);
  });

  it('removes the teleport and the other door link when it points back here', async () => {
    details.load.mockResolvedValue(reply({ detailsToken: 'other', teleport: { door: '000801:Base.esm', position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } } }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Remove teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(details.load).toHaveBeenCalledWith('000900:Base.esm');
    expect(edit.onEdit).toHaveBeenCalledWith({ teleport: null }, [{ formKey: '000900:Base.esm', changes: { teleport: null, detailsToken: 'other' } }]);
  });

  it('leaves the other door alone on remove when it links elsewhere or the box is unticked', async () => {
    details.load.mockResolvedValue(reply({ teleport: { door: '000555:Base.esm', position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } } }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Remove teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0]).toEqual([{ teleport: null }, []]);
    cleanup();
    const unticked = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={unticked} />);
    fireEvent.click(screen.getByLabelText("Remove the other door's link too"));
    fireEvent.click(button('Remove teleport'));
    await waitFor(() => expect(unticked.onEdit).toHaveBeenCalledTimes(1));
    expect(unticked.onEdit.mock.calls[0]).toEqual([{ teleport: null }, []]);
  });

  it('removes nothing when the other door cannot be read, until the option is unticked', async () => {
    details.load.mockRejectedValueOnce(new Error('gone')).mockResolvedValueOnce(reply({ error: 'gone' }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} edit={edit} />);
    fireEvent.click(button('Remove teleport'));
    expect(await screen.findByText(/could not be read, so nothing was removed/)).toBeTruthy();
    fireEvent.click(button('Remove teleport'));
    await waitFor(() => expect(details.load).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(button('Remove teleport').disabled).toBe(false));
    expect(edit.onEdit).not.toHaveBeenCalled();

    fireEvent.click(screen.getByLabelText("Remove the other door's link too"));
    expect(screen.queryByText(/nothing was removed/)).toBeNull();
    fireEvent.click(button('Remove teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0]).toEqual([{ teleport: null }, []]);
  });

  it('holds Apply until the new door lookup answers, and a failed lookup never stands in for no teleport', async () => {
    let fail: (error: Error) => void = () => {};
    details.load.mockReturnValueOnce(new Promise((_, reject) => { fail = reject; }));
    const edit = editWith();
    render(<ReferenceTeleportEditor formKey="000801:Base.esm" teleport={teleport} landing={{ position: [5, 6, 7], rotation: [0, 0, 45] }} edit={edit} />);
    fireEvent.click(button('Pick door'));
    fireEvent.click(button('Stub Teleport door'));
    expect(button('Apply teleport').disabled).toBe(true);
    fail(new Error('gone'));
    expect(await screen.findByText(/teleport data could not be read/)).toBeTruthy();
    expect(screen.queryByText(/gets one that lands at this door/)).toBeNull();
    expect(button('Apply teleport').disabled).toBe(true);

    fireEvent.click(screen.getByLabelText('Point the new door back at this door'));
    expect(button('Apply teleport').disabled).toBe(false);
    fireEvent.click(button('Apply teleport'));
    await waitFor(() => expect(edit.onEdit).toHaveBeenCalledTimes(1));
    expect(edit.onEdit.mock.calls[0][1]).toEqual([]);
  });
});
