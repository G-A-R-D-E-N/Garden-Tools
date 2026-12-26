import { HashRouter, Routes, Route, Navigate, useParams } from 'react-router-dom';
import { DialogProvider } from './core/dialogs';
import { loadFo4Schemas, useFo4SchemaError, useFo4SchemaVersion } from './core/fo4Schema';
import MainShell from './shell/MainShell';
import Assistant from './assistant/Assistant';
import CellPanel from './panels/cell/CellPanel';
import CellPopoutWindow from './popout/CellPopoutWindow';
import HkxPopoutWindow from './popout/HkxPopoutWindow';
import { CELL_POPOUT_ROUTE } from './popout/cellPopoutProtocol';
import { HKX_POPOUT_ROUTE } from './popout/hkxPopoutProtocol';
import { closePopoutWindow } from './popout/popoutWindow';

function PopoutWindowRoute() {
  const { windowId } = useParams<{ windowId: string }>();
  if (windowId === CELL_POPOUT_ROUTE) return <CellPopoutWindow />;
  if (windowId === HKX_POPOUT_ROUTE) return <HkxPopoutWindow />;
  if (windowId && windowId.startsWith('cell-window-')) {
    return <CellPanel standalone onClose={closePopoutWindow} />;
  }
  return <MainShell />;
}

function App() {
  useFo4SchemaVersion();
  const schemaError = useFo4SchemaError();
  return (
    <DialogProvider>
    {schemaError && (
      <div role="alert" style={{ padding: '6px 12px', background: '#5c1d1d', color: '#fff', display: 'flex', alignItems: 'center', gap: '8px', fontSize: '12px' }}>
        <span>{schemaError}</span>
        <button type="button" onClick={() => void loadFo4Schemas()}>Retry</button>
      </div>
    )}
    <HashRouter>
      <Routes>
        <Route path="/" element={<Navigate to="/main" replace />} />
        <Route path="/main" element={<MainShell />} />
        <Route path={`/popout/${CELL_POPOUT_ROUTE}`} element={<CellPopoutWindow />} />
        <Route path={`/popout/${HKX_POPOUT_ROUTE}`} element={<HkxPopoutWindow />} />
        <Route path="/popout/:windowId" element={<PopoutWindowRoute />} />
      </Routes>
    </HashRouter>
    <Assistant />
    </DialogProvider>
  );
}

export default App;
