import { HashRouter, Routes, Route, Navigate, useParams } from 'react-router-dom';
import { DialogProvider } from './core/dialogs';
import MainShell from './Shell/MainShell';
import Assistant from './assistant/Assistant';
import CellPanel from './panels/cell/CellPanel';
import CellPopoutWindow from './popout/CellPopoutWindow';
import HkxPopoutWindow from './popout/HkxPopoutWindow';
import { CELL_POPOUT_ROUTE } from './popout/cellPopoutProtocol';
import { HKX_POPOUT_ROUTE } from './popout/hkxPopoutProtocol';

function PopoutWindowRoute() {
  const { windowId } = useParams<{ windowId: string }>();
  if (windowId && windowId.startsWith('cell-window-')) {
    return <CellPanel standalone onClose={() => window.close()} />;
  }
  return <MainShell />;
}

function App() {
  return (
    <DialogProvider>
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
