import DataFilePicker from '../../dataFiles/DataFilePicker';
import type { Studio } from './useStudio';

const OSP_OPEN = 'Outfit Studio project (*.osp)|*.osp|All files|*.*';
const OSD_OPEN = 'Outfit Studio slider data (*.osd)|*.osd|All files|*.*';
const TRI_OPEN = 'Morph file (*.tri)|*.tri|All files|*.*';

export default function StudioBodyFiles({ studio }: { studio: Studio }) {
  const { nif } = studio;
  const { busy, setError, guard } = studio.status;
  const { bodyPath, files, listing, loadBody, chooseBody, chooseFile, chooseSet } = studio.body;
  return (
    <div className="slider-studio-files" aria-label="Body">
      <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseBody()}>Choose body NIF</button>
      <DataFilePicker
        extensions={['.nif']}
        kind="body NIF"
        label="Body from Data…"
        disabled={!nif || busy}
        defaultOpen={bodyPath === ''}
        onError={setError}
        onOpen={file => void guard(() => loadBody(file.diskPath, files))}
      />
      <span className="nif-flabel slider-studio-path" title={bodyPath}>{bodyPath || 'no body chosen'}</span>
      <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.osp || 'no .osp chosen'}
              onClick={() => void chooseFile('osp', 'Select the Outfit Studio .osp project', OSP_OPEN)}>.osp</button>
      <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.osd || 'no .osd chosen'}
              onClick={() => void chooseFile('osd', 'Select the Outfit Studio .osd slider data', OSD_OPEN)}>.osd</button>
      <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.tri || 'no .tri chosen'}
              onClick={() => void chooseFile('tri', 'Select the .tri morph file', TRI_OPEN)}>.tri</button>
      <DataFilePicker
        extensions={['.osp', '.osd', '.tri']}
        kind="slider file"
        label="Sliders from Data…"
        disabled={bodyPath === '' || busy}
        onError={setError}
        onOpen={file => {
          const lower = file.path.toLowerCase();
          const key: 'osp' | 'osd' | 'tri' = lower.endsWith('.osd') ? 'osd' : lower.endsWith('.tri') ? 'tri' : 'osp';
          void guard(() => loadBody(bodyPath, { ...files, [key]: file.diskPath, set: key === 'osp' ? '' : files.set }));
        }}
      />
      {listing.sets.length > 1 ? (
        <select className="nif-in" value={files.set} aria-label="Slider set" disabled={busy}
                onChange={e => void chooseSet(e.target.value)}>
          {listing.sets.map(set => <option key={set} value={set}>{set}</option>)}
        </select>
      ) : null}
      <span className="nif-flabel slider-studio-path">
        {[files.osp, files.osd, files.tri].filter(Boolean).join('  |  ') || 'no slider files chosen'}
      </span>
    </div>
  );
}
