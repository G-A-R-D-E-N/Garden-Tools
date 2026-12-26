import type { FormEvent } from 'react';
import { Archive, Database, FileUp, RotateCcw, RotateCw, Save as SaveIcon, X as CloseIcon } from 'lucide-react';
import { dataFilesAvailable } from '../../dataFiles/dataFilesClient';
import type { SwfMovie, useSwfOpen } from './useSwfMovie';

export function SwfHeader({ movie, doc, dataListOpen, onToggleDataList, onClose }: {
  movie: SwfMovie;
  doc: ReturnType<typeof useSwfOpen>;
  dataListOpen: boolean;
  onToggleDataList: () => void;
  onClose: () => void;
}) {
  const { state, command, saveAs } = movie;
  const { path, setPath, busy, docName, documentId, open, browse } = doc;
  const fileName = docName.split(/[\\/]/).pop() ?? docName;
  const opened = documentId > 0;

  const submitPath = (event: FormEvent) => {
    event.preventDefault();
    if (!busy) void open(path);
  };

  return (
    <header className="swf-head">
      <div className="swf-title">
        <strong>Interface (SWF)</strong>
        <span className={`swf-docname${opened ? '' : ' is-empty'}`} title={docName}>{opened ? fileName : 'No movie open'}</span>
        {state.dirty && <span className="swf-dirty">Unsaved changes</span>}
      </div>
      <div className="swf-open">
        <button type="button" className="button button-primary" onClick={() => void browse()}><FileUp size={14} /> Open file…</button>
        <button type="button" className="button" onClick={() => void movie.archives.browseArchives()}><Archive size={14} /> From game archives…</button>
        {dataFilesAvailable() && (
          <button type="button" className="button" aria-expanded={dataListOpen} onClick={onToggleDataList}
            title="List every SWF in the loaded Data folder or MO2 profile, loose and packed"><Database size={14} /> From Data…</button>
        )}
        <form className="swf-pathform" onSubmit={submitPath}>
          <input
            aria-label="SWF path"
            value={path}
            onChange={event => setPath(event.target.value)}
            placeholder="Full path to a .swf in your Data, MO2 or output folder"
          />
          <button type="submit" className="button" disabled={busy || !path.trim()}>Open</button>
        </form>
      </div>
      <div className="swf-history">
        <button type="button" className="button" onClick={() => void command('undo')} disabled={state.undo === 0} title="Undo"><RotateCcw size={14} /> Undo</button>
        <button type="button" className="button" onClick={() => void command('redo')} disabled={state.redo === 0} title="Redo"><RotateCw size={14} /> Redo</button>
        <button
          type="button"
          className="button"
          disabled={!opened}
          onClick={() => void (state.archived ? saveAs() : command('save'))}
          title={state.archived ? 'Save As' : 'Save'}
        >
          <SaveIcon size={14} /> {state.archived ? 'Save as…' : 'Save'}
        </button>
        <button type="button" className="button swf-close" onClick={onClose} title="Close the SWF editor"><CloseIcon size={14} /> Close</button>
      </div>
    </header>
  );
}

export function SwfArchivePicker({ archives, onPick }: { archives: SwfMovie['archives']; onPick: (name: string) => void }) {
  const { archiveSwfs, visibleArchives, archiveFilter, setArchiveFilter, clear } = archives;
  return (
    <section className="swf-archives" aria-label="Game archive picker">
      <div className="swf-archives-head">
        <strong>Pick a movie from the game archives</strong>
        <span className="swf-muted">{visibleArchives.length} of {archiveSwfs.length} movies</span>
        <button type="button" className="button" onClick={clear}>Cancel</button>
      </div>
      <input
        aria-label="Filter archive movies"
        placeholder="Filter by name, for example pipboy or hud"
        value={archiveFilter}
        onChange={event => setArchiveFilter(event.target.value)}
      />
      <select aria-label="Game archive SWFs" size={10} value="" onChange={event => onPick(event.target.value)}>
        {visibleArchives.map(item => <option key={item.path} value={item.path}>{item.path} ({item.archive})</option>)}
      </select>
    </section>
  );
}

export function SwfEmpty() {
  return (
    <div className="swf-empty">
      <div className="swf-empty-card">
        <h2>Open a Scaleform movie</h2>
        <p>Fallout 4 builds its menus and HUD from SWF files. Open one to see its stage, move the objects placed on it, edit text fields and frame labels, and read or patch its ActionScript.</p>
        <ul>
          <li>Use the Open file button to pick a .swf anywhere on disk.</li>
          <li>Use the game archives button to list the menus packed in the game's BA2 files. Those save through Save as.</li>
          <li>Or paste a full path into the box and press Enter. A typed path must sit inside your Data, MO2 or output folder.</li>
        </ul>
      </div>
    </div>
  );
}
