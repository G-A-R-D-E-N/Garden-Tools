import { useState } from 'react';
import { AlertTriangle, Box, Film, Image, Square, Type } from 'lucide-react';
import DataFileBrowser from '../../dataFiles/DataFileBrowser';
import { dataFilesAvailable } from '../../dataFiles/dataFilesClient';
import { useDialogs } from '../../core/useDialogs';
import SwfAbcPage from './SwfAbcPage';
import './SwfPanel.css';
import { SwfInspector, SwfReportPage } from './SwfInspector';
import { SwfImportCard } from './SwfImportCard';
import { SwfLibrary } from './SwfLibrary';
import { SwfArchivePicker, SwfEmpty, SwfHeader } from './SwfChrome';
import { SwfStage } from './SwfStage';
import { useSwfMovie, useSwfOpen } from './useSwfMovie';

function kindIcon(kind: string) {
  if (kind === 'EditText') return <Type size={13} />;
  if (kind === 'Sprite') return <Film size={13} />;
  if (kind === 'Bitmap') return <Image size={13} />;
  if (kind === 'Shape') return <Square size={13} />;
  return <Box size={13} />;
}

export default function SwfPanel({ onClose }: { onClose: () => void }) {
  const { confirm: askConfirm } = useDialogs();
  const movie = useSwfMovie();
  const doc = useSwfOpen(movie);
  const { timeline, frame, state, error, characters, labels, placements, abc, report, archives } = movie;
  const { busy, documentId, openWith } = doc;
  const [dataListOpen, setDataListOpen] = useState(() => dataFilesAvailable());
  const [page, setPage] = useState<'movie' | 'abc' | 'report'>('movie');
  const opened = documentId > 0;

  const requestClose = async () => {
    if (state.dirty && !await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'The open SWF has unsaved changes. Closing the panel discards them.',
    })) return;
    onClose();
  };

  return (
    <div className="swf-panel">
      <SwfHeader movie={movie} doc={doc} dataListOpen={dataListOpen}
        onToggleDataList={() => setDataListOpen(value => !value)} onClose={() => void requestClose()} />
      {dataListOpen && (
        <div className="swf-archives">
          <DataFileBrowser extensions={['.swf']} kind="SWF" onClose={() => setDataListOpen(false)} disabled={busy}
            onPick={async row => { setDataListOpen(false); await openWith(bridge => bridge.OpenAsset(row.path), row.path); }} />
        </div>
      )}
      {archives.archiveSwfs.length > 0 && (
        <SwfArchivePicker archives={archives} onPick={name => void openWith(bridge => bridge.OpenArchived(name), name)} />
      )}
      {error && <div className="swf-error swf-banner"><AlertTriangle size={14} /> {error}</div>}
      {!opened && <SwfEmpty />}
      {opened && (
        <div className="swf-tabs" role="tablist">
          <button type="button" role="tab" aria-selected={page === 'movie'} onClick={() => setPage('movie')}>Stage</button>
          <button type="button" role="tab" aria-selected={page === 'abc'} onClick={() => setPage('abc')}>ActionScript 3</button>
          <button type="button" role="tab" aria-selected={page === 'report'} onClick={() => setPage('report')}>Report</button>
        </div>
      )}
      <div className="swf-body" hidden={!opened || page !== 'movie'}>
        <SwfLibrary
          characters={characters.characters} visibleCharacters={characters.visibleCharacters} characterFilter={characters.characterFilter}
          setCharacterFilter={characters.setCharacterFilter} pickedCharacter={characters.pickedCharacter} pickCharacter={characters.pickCharacter}
          kindIcon={kindIcon} labels={labels.labels} selectedLabel={labels.selectedLabel} setSelectedLabel={labels.setSelectedLabel}
          timeline={timeline} labelOwner={labels.labelOwner} labelName={labels.labelName} setLabelName={labels.setLabelName}
          renameLabel={labels.renameLabel} removeLabel={labels.removeLabel} addLabel={labels.addLabel} frame={frame}
          placements={placements.placements} placementTag={placements.placementTag}
          setPickedInstance={placements.setPickedInstance} pickPlacement={placements.pickPlacement}
        />
        <SwfStage movie={movie} />
        <SwfInspector
          editTag={characters.editTag} placementTag={placements.placementTag} editText={characters.editText} setEditText={characters.setEditText}
          boundsDraft={characters.boundsDraft} setBoundsDraft={characters.setBoundsDraft} applyEditText={characters.applyEditText}
          placementDepth={placements.placementDepth} setPlacementDepth={placements.setPlacementDepth} applyDepth={placements.applyDepth}
          matrixDraft={placements.matrixDraft} setMatrixDraft={placements.setMatrixDraft} applyTransform={placements.applyTransform}
          insertKeyframe={placements.insertKeyframe} frame={frame} shapeSvg={characters.shapeSvg} bitmapSrc={characters.bitmapSrc}
          footer={<SwfImportCard key={documentId} onImport={movie.importBitmap} onError={movie.setError} />}
        />
      </div>
      <SwfReportPage
        opened={opened} active={page === 'report'} inspectError={report.inspectError} inspectText={report.inspectText}
        actionTags={report.actionTags} avm1={report.avm1} avm1Error={report.avm1Error} pickActionTag={report.pickActionTag}
      />
      <div className="swf-page" hidden={!opened || page !== 'abc'}>
        <SwfAbcPage key={documentId} blocks={abc.abcBlocks} error={abc.abcError} revision={state.revision} onApplied={movie.abcApplied} />
      </div>
    </div>
  );
}
