import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import RecordModelPreview from './RecordModelPreview';

vi.mock('../../assetBrowser/preview/OrbitPreview', () => ({
  default: ({ modelPath, onMissing }: { modelPath: string | readonly string[]; onMissing?: (paths: string[]) => void }) =>
    <div>
      orbit {typeof modelPath === 'string' ? modelPath : modelPath.join(',')}
      {onMissing && <button type="button" onClick={() => onMissing(['actors\\character\\head.nif'])}>fail head</button>}
    </div>,
}));

const model = (Values: string[]): ConflictFieldRow => ({
  Field: 'Model\\MODL - Model FileName', DisplayLabel: 'Model FileName', Level: 1, Values, Differs: false,
  Statuses: [], Severity: '', Kind: 'Value', Group: '', GroupLabel: '', IsSummary: false, HasChildren: false,
  EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
});
const matrix = (Rows: ConflictFieldRow[], Type = 'STAT'): ConflictMatrix => ({
  FormKey: '000900:Base.esm', EditorID: 'Crate', Type, Winner: 'Patch.esp',
  Plugins: ['Base.esm', 'Patch.esp'], Rows, Level: '',
});
const human = { formKey: '000013:Fallout4.esm', editorId: 'HumanRace' };
const mutant = { formKey: '01A009:Fallout4.esm', editorId: 'SuperMutantRace' };

function openPreview() {
  const details = document.querySelector('details')!;
  details.open = true;
  fireEvent(details, new Event('toggle'));
}

beforeEach(() => localStorage.clear());
afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('RecordModelPreview', () => {
  it('starts closed, shows the winning model once opened and remembers the choice', () => {
    const { unmount } = render(<RecordModelPreview matrix={matrix([model(['Old.nif', 'New.nif'])])} col={1} />);
    const summary = screen.getByText('Model preview: New.nif');
    expect(screen.queryByText(/orbit/)).toBeNull();
    const details = summary.closest('details')!;
    details.open = true;
    fireEvent(details, new Event('toggle'));
    expect(screen.getByText('orbit New.nif')).toBeTruthy();
    expect(localStorage.getItem('rvModelPreviewOpen')).toBe('1');
    unmount();

    render(<RecordModelPreview matrix={matrix([model(['Old.nif', 'New.nif'])])} col={0} />);
    expect(screen.getByText('orbit Old.nif')).toBeTruthy();
  });

  it('renders nothing for a record without a model', () => {
    const { container } = render(<RecordModelPreview matrix={matrix([model(['', ''])])} col={1} />);
    expect(container.innerHTML).toBe('');
  });

  it('shows an armor worn on the picked race and body and keeps the world model a click away', async () => {
    const GetFormVisual = vi.fn(async (_key: string, race: string, sex: string) => ({
      kind: 'ARMO', race: race === mutant.formKey ? mutant : human, female: sex === 'female', races: [human, mutant],
      models: [sex === 'female' ? 'armor\\test\\bodyf.nif' : 'armor\\test\\bodym.nif'], stubs: [],
    }));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetFormVisual } } } });
    const world = { ...model(['', 'Armor\\Test\\Ground.nif']), Field: 'Male world model\\MOD2 - Model FileName' };
    render(<RecordModelPreview matrix={matrix([world], 'ARMO')} col={1} />);
    openPreview();
    expect(screen.getByText('orbit Armor\\Test\\Ground.nif')).toBeTruthy();
    fireEvent.click(screen.getByLabelText('Worn'));
    expect(await screen.findByText('orbit armor\\test\\bodym.nif')).toBeTruthy();
    expect(GetFormVisual).toHaveBeenLastCalledWith('000900:Base.esm', '', 'male');
    fireEvent.change(screen.getByLabelText('Preview race'), { target: { value: mutant.formKey } });
    fireEvent.change(screen.getByLabelText('Preview body'), { target: { value: 'female' } });
    await waitFor(() => expect(GetFormVisual).toHaveBeenLastCalledWith('000900:Base.esm', mutant.formKey, 'female'));
    expect(await screen.findByText('orbit armor\\test\\bodyf.nif')).toBeTruthy();
  });

  it('shows an actor from its resolved parts and says which parts could not be shown', async () => {
    const GetFormVisual = vi.fn(async () => JSON.stringify({
      kind: 'NPC_', race: human, female: false, races: [], models: ['actors\\character\\body.nif', 'actors\\character\\head.nif'],
      stubs: ['outfit 000123:Base.esm is not a live OTFT record'],
    }));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetFormVisual } } } });
    render(<RecordModelPreview matrix={matrix([], 'NPC_')} col={1} />);
    expect(screen.getByText('Actor preview, as loaded')).toBeTruthy();
    openPreview();
    expect(await screen.findByText('orbit actors\\character\\body.nif,actors\\character\\head.nif')).toBeTruthy();
    expect(screen.getByText(/One part could not be shown: outfit 000123/)).toBeTruthy();
    expect(screen.queryByText(/failed to load/)).toBeNull();
    fireEvent.click(screen.getByText('fail head'));
    expect(screen.getByText(/One mesh failed to load: actors\\character\\head\.nif/)).toBeTruthy();
    expect(screen.queryByLabelText('Preview race')).toBeNull();
    expect(GetFormVisual).toHaveBeenCalledWith('000900:Base.esm', '', '');
  });
});
