import { useEffect, useState } from 'react';
import { getBackend, type ConflictMatrix } from '../../core/backend';
import { errorText } from '../../core/errors';
import { unavailableReason } from '../../core/unportedMethods';
import OrbitPreview from '../../assetBrowser/preview/OrbitPreview';
import { recordModelPath } from './objectBounds';

const OPEN_KEY = 'rvModelPreviewOpen';
const WORN_TYPES = new Set(['ARMO', 'NPC_']);

interface VisualRace { formKey: string; editorId: string }
export interface FormVisual {
  kind: 'ARMO' | 'NPC_';
  race: VisualRace | null;
  female: boolean;
  races: VisualRace[];
  models: string[];
  stubs: string[];
}

const raceName = (race: VisualRace) => race.editorId || race.formKey;

function WornControls({ visual, race, sex, onRace, onSex }: {
  visual: FormVisual; race: string; sex: string; onRace: (race: string) => void; onSex: (sex: string) => void;
}) {
  const pickedRace = race || visual.race?.formKey || '';
  return (
    <div className="rv-model-controls">
      <label>Race{' '}
        <select aria-label="Preview race" value={pickedRace} onChange={e => onRace(e.target.value)}>
          {visual.race && !visual.races.some(r => r.formKey === visual.race?.formKey) && (
            <option value={visual.race.formKey}>{raceName(visual.race)}</option>
          )}
          {visual.races.map(r => <option key={r.formKey} value={r.formKey}>{raceName(r)}</option>)}
        </select>
      </label>
      <label>Body{' '}
        <select aria-label="Preview body" value={sex} onChange={e => onSex(e.target.value)}>
          <option value="male">Male</option>
          <option value="female">Female</option>
        </select>
      </label>
    </div>
  );
}

function WornProblems({ stubs, unloaded }: { stubs: string[]; unloaded: string[] }) {
  return (
    <>
      {stubs.length > 0 && (
        <span className="rv-model-note" title={stubs.join('\n')}>
          {stubs.length === 1 ? 'One part could not be shown: ' : `${stubs.length} parts could not be shown, first: `}{stubs[0]}
        </span>
      )}
      {unloaded.length > 0 && (
        <span className="rv-model-note" title={unloaded.join('\n')}>
          {unloaded.length === 1 ? 'One mesh failed to load: ' : `${unloaded.length} meshes failed to load, first: `}{unloaded[0]}
        </span>
      )}
    </>
  );
}

function WornPreview({ formKey, armor }: { formKey: string; armor: boolean }) {
  const [race, setRace] = useState('');
  const [sex, setSex] = useState(armor ? 'male' : '');
  const [result, setResult] = useState<{ key: string; problem: string } | null>(null);
  const [visual, setVisual] = useState<FormVisual | null>(null);
  const [failed, setFailed] = useState<{ models: string; paths: string[] }>({ models: '', paths: [] });
  const request = `${formKey}|${race}|${sex}`;
  useEffect(() => {
    const backend = getBackend();
    let live = true;
    const read = backend?.GetFormVisual
      ? backend.GetFormVisual(formKey, race, sex).then(raw => (typeof raw === 'string' ? JSON.parse(raw) : raw) as FormVisual)
      : Promise.reject(new Error(unavailableReason('backend', 'GetFormVisual') ?? 'Worn previews need the desktop app.'));
    read.then(
      loaded => { if (live) { setVisual(loaded); setResult({ key: request, problem: '' }); } },
      error => { if (live) setResult({ key: request, problem: errorText(error) }); },
    );
    return () => { live = false; };
  }, [formKey, race, sex, request]);
  const settled = result?.key === request ? result : null;
  if (!visual && !settled) return <span className="rv-model-note">Working out the worn models…</span>;
  if (!visual) return <span className="rv-model-note">{settled?.problem}</span>;
  const modelsKey = visual.models.join('\n');
  const unloaded = failed.models === modelsKey ? failed.paths : [];
  return (
    <div className="rv-model-worn">
      {armor && <WornControls visual={visual} race={race} sex={sex} onRace={setRace} onSex={setSex} />}
      {!settled && <span className="rv-model-note">Working out the worn models…</span>}
      {settled?.problem && <span className="rv-model-note">{settled.problem}</span>}
      {settled && !settled.problem && (visual.models.length > 0
        ? <OrbitPreview modelPath={visual.models} onMissing={paths => setFailed({ models: modelsKey, paths })} />
        : <span className="rv-model-note">{armor ? 'No armor addon on this armor fits that race.' : 'This actor has no model to show.'}</span>)}
      {settled && !settled.problem && <WornProblems stubs={visual.stubs} unloaded={unloaded} />}
    </div>
  );
}

export default function RecordModelPreview({ matrix, col }: { matrix: ConflictMatrix; col: number }) {
  const [open, setOpen] = useState(() => localStorage.getItem(OPEN_KEY) === '1');
  const [worn, setWorn] = useState(matrix.Type === 'NPC_');
  const modelPath = recordModelPath(matrix, col);
  const wornKind = WORN_TYPES.has(matrix.Type);
  if (modelPath === '' && !wornKind) return null;
  const plugin = matrix.Plugins[col] ?? '';
  const showWorn = wornKind && (worn || modelPath === '');
  const title = showWorn ? `${matrix.Type === 'NPC_' ? 'Actor' : 'Worn'} preview, as loaded` : `Model preview: ${modelPath}`;
  return (
    <details className="rv-dest-section rv-model-section" open={open}
             onToggle={e => {
               const next = e.currentTarget.open;
               setOpen(next);
               localStorage.setItem(OPEN_KEY, next ? '1' : '0');
             }}>
      <summary className="rv-dest-summary" title={showWorn ? title : `${modelPath} (from ${plugin})`}>{title}</summary>
      {open && (
        <div className="rv-model-preview">
          {matrix.Type === 'ARMO' && modelPath !== '' && (
            <div className="rv-model-controls" role="group" aria-label="Preview view">
              <label><input type="radio" name="rv-model-view" checked={!worn} onChange={() => setWorn(false)} /> World model</label>
              <label><input type="radio" name="rv-model-view" checked={worn} onChange={() => setWorn(true)} /> Worn</label>
            </div>
          )}
          {showWorn
            ? <WornPreview key={matrix.FormKey} formKey={matrix.FormKey} armor={matrix.Type === 'ARMO'} />
            : <OrbitPreview modelPath={modelPath} />}
        </div>
      )}
    </details>
  );
}
