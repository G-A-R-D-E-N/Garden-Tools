import { useEffect, useRef, useState } from 'react';
import { Boxes, PanelTopClose } from 'lucide-react';
import { getCell, type CellLightingData, type CellPlacedReference } from '../core/backend';
import CellViewport from '../panels/cell/viewport/CellViewport';
import { fetchMissingGeometry, referenceModelPaths, type CellGeoMap } from '../panels/cell/viewport/cellGeometry';
import { LIGHTING_SETTINGS_STORAGE_KEY, readStoredSettings } from '../panels/cell/viewport/cellLighting';
import { loadCellTexture } from '../panels/cell/viewport/cellTextureLoad';
import { useCellSky } from '../panels/cell/viewport/useCellSky';
import { useActorPoses } from '../panels/cell/viewport/useActorPoses';
import { openCellPopoutLink, type CellPopoutLink } from './cellPopoutChannel';
import { isCellMainMessage, type CellPopoutIntent } from './cellPopoutProtocol';
import { closePopoutWindow, onPopoutWindowClosing, readPopoutChannelId } from './popoutWindow';
import './CellPopoutWindow.css';

function useStoredLightSettings() {
  const [lightSettings, setLightSettings] = useState(readStoredSettings);
  useEffect(() => {
    const onStorage = (event: StorageEvent) => {
      if (event.key === null || event.key === LIGHTING_SETTINGS_STORAGE_KEY) setLightSettings(readStoredSettings());
    };
    window.addEventListener('storage', onStorage);
    return () => window.removeEventListener('storage', onStorage);
  }, []);
  return lightSettings;
}

function useFullscreenKey() {
  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      if (event.key !== 'F11') return;
      event.preventDefault();
      const toggle = document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen();
      void toggle.catch(() => undefined);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
}

export default function CellPopoutWindow() {
  const [references, setReferences] = useState<CellPlacedReference[]>([]);
  const [cellIdentity, setCellIdentity] = useState<{ cellKey: string | null; loadVersion: number }>({ cellKey: null, loadVersion: 0 });
  const [lighting, setLighting] = useState<CellLightingData | null>(null);
  const [hiddenTypes, setHiddenTypes] = useState<Set<string>>(() => new Set());
  const [hiddenRefs, setHiddenRefs] = useState<Set<string>>(() => new Set());
  const [selectedKey, setSelectedKey] = useState<string | null>(null);
  const lightSettings = useStoredLightSettings();
  useFullscreenKey();
  const [geometry, setGeometry] = useState<CellGeoMap>({});
  const [status, setStatus] = useState('Waiting for the cell viewer…');
  const skyData = useCellSky(getCell(), cellIdentity.cellKey);
  const linkRef = useRef<CellPopoutLink | null>(null);
  const geometryRef = useRef<CellGeoMap>({});
  const scene = useActorPoses(references, geometry, line => linkRef.current?.post({ kind: 'log', line }));

  useEffect(() => {
    const link = openCellPopoutLink(value => {
      if (!isCellMainMessage(value)) return;
      if (value.kind === 'references') {
        setCellIdentity({ cellKey: value.cellKey, loadVersion: value.loadVersion });
        setReferences(value.references);
        setLighting(value.lighting);
        document.title = value.cellKey ? `FO4IDE Cell Viewport — ${value.cellKey}` : 'FO4IDE Cell Viewport';
      } else if (value.kind === 'sync') {
        setHiddenTypes(new Set(value.hiddenTypes));
        setHiddenRefs(new Set(value.hiddenRefs));
        setSelectedKey(value.selectedKey);
      } else {
        closePopoutWindow();
      }
    }, readPopoutChannelId(window.location.hash));
    linkRef.current = link;
    link.post({ kind: 'hello' });
    const bye = () => link.post({ kind: 'bye' });
    window.addEventListener('pagehide', bye);
    const offClosing = onPopoutWindowClosing(bye);
    return () => {
      offClosing();
      window.removeEventListener('pagehide', bye);
      bye();
      link.close();
      linkRef.current = null;
    };
  }, []);

  useEffect(() => {
    geometryRef.current = geometry;
  }, [geometry]);

  useEffect(() => {
    let live = true;
    const paths = new Set(referenceModelPaths(references));
    const retained = Object.fromEntries(Object.entries(geometryRef.current).filter(([path]) => paths.has(path)));
    geometryRef.current = retained;
    setGeometry(retained);
    void fetchMissingGeometry(getCell() ?? null, references, retained, () => live, line => setStatus(line))
      .then(fetched => {
        if (live && fetched) setGeometry(prev => ({ ...prev, ...fetched }));
      });
    return () => {
      live = false;
    };
  }, [references]);

  const send = (intent: CellPopoutIntent) => linkRef.current?.post(intent);

  const dockBack = () => {
    send({ kind: 'bye' });
    closePopoutWindow();
  };

  return (
    <div className="cell-popout-root">
      <div className="cell-popout-bar">
        <span className="cell-popout-title">
          <Boxes size={14} /> Cell viewport{cellIdentity.cellKey ? ` · ${cellIdentity.cellKey}` : ''}
        </span>
        <span className="cell-popout-status">{status}</span>
        <button className="papyrus-copy" onClick={dockBack} title="Return the viewport to the cell viewer">
          <PanelTopClose size={13} /> Dock back
        </button>
      </div>
      <div className="cell-popout-stage">
        <CellViewport
          references={scene.references}
          geometry={scene.geometry}
          lighting={lighting}
          skyData={skyData}
          lightSettings={lightSettings}
          loadTexture={loadCellTexture}
          hiddenTypes={hiddenTypes}
          hiddenRefs={hiddenRefs}
          selectedKey={selectedKey}
          onSelect={ref => send({ kind: 'select', formKey: ref?.formKey ?? null })}
          onHideSelected={() => { if (selectedKey) send({ kind: 'hide', formKey: selectedKey }); }}
          onUnhideAll={() => send({ kind: 'unhideAll' })}
          onToggleMarkers={() => send({ kind: 'toggleMarkers' })}
          onDeleteSelected={() => { if (selectedKey) send({ kind: 'delete', formKey: selectedKey }); }}
          onDuplicateSelected={() => { if (selectedKey) send({ kind: 'duplicate', formKey: selectedKey }); }}
          onMoveEnd={reference => send({ kind: 'move', reference })}
          onReferenceDoubleClick={reference => send({ kind: 'details', formKey: reference.formKey })}
          onPlaceDrop={(payload, point) => { if (cellIdentity.cellKey) send({ kind: 'drop', cellKey: cellIdentity.cellKey, loadVersion: cellIdentity.loadVersion, payload, point }); }}
          onDropLog={line => send({ kind: 'log', line })}
        />
        {references.length === 0 && <div className="nif-view-empty cell-view-overlay">No cell is loaded in the cell viewer.</div>}
      </div>
    </div>
  );
}
