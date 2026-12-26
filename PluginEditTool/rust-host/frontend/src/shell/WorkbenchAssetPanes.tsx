import SwfPanel from '../panels/swf/SwfPanel';
import NifPanel from '../panels/nif/NifPanel';
import SliderStudioPanel from '../panels/nif/SliderStudioPanel';
import VehiclePanel from '../panels/vehicle/VehiclePanel';
import ClothPanel from '../panels/cloth/ClothPanel';
import AssetPipelinePanel from '../panels/assetpipeline/AssetPipelinePanel';
import ArchivePanel from '../panels/archive/ArchivePanel';
import TextureScanPanel from '../panels/texturescan/TextureScanPanel';
import ImageToolsPanel from '../panels/imagetools/ImageToolsPanel';
import AudioPanel from '../panels/audio/AudioPanel';
import VoicePanel from '../panels/voice/VoicePanel';
import MaterialPanel from '../panels/material/MaterialPanel';
import CellPanel from '../panels/cell/CellPanel';
import PrevisPanel from '../panels/previs/PrevisPanel';
import HkxPanel from '../panels/hkx/HkxPanel';
import LodPanel from '../panels/lod/LodPanel';
import WeaponFitPanel from '../panels/weaponfit/WeaponFitPanel';
import type { PaneRenderer } from './WorkbenchPaneTypes';

export const ASSET_PANE_RENDERERS = {
  swf: p => <SwfPanel onClose={() => p.onCloseTab('swf')} />,
  nif: p => <NifPanel onClose={() => p.onCloseTab('nif')} openRequest={p.nifRequest} onOpenRequestHandled={p.clearNifRequest} />,
  'slider-studio': p => <SliderStudioPanel onClose={() => p.onCloseTab('slider-studio')} />,
  vehicle: p => <VehiclePanel onClose={() => p.onCloseTab('vehicle')} />,
  cloth: p => <ClothPanel onClose={() => p.onCloseTab('cloth')} />,
  'asset-pipeline': p => <AssetPipelinePanel onClose={() => p.onCloseTab('asset-pipeline')} />,
  archive: p => <ArchivePanel onClose={() => p.onCloseTab('archive')} openRequest={p.archiveRequest} onOpenRequestHandled={p.clearArchiveRequest} />,
  'image-tools': p => <ImageToolsPanel onClose={() => p.onCloseTab('image-tools')} />,
  'texture-scan': p => (
    <TextureScanPanel
      onClose={() => p.onCloseTab('texture-scan')}
      onOpenArchive={(path, filter) => {
        p.setArchiveRequest({ path, filter });
        p.onSelectMenu('archive');
      }}
    />
  ),
  audio: p => <AudioPanel onClose={() => p.onCloseTab('audio')} />,
  voice: p => <VoicePanel onClose={() => p.onCloseTab('voice')} />,
  materials: p => <MaterialPanel onClose={() => p.onCloseTab('materials')} />,
  cell: p => <CellPanel onClose={() => p.onCloseTab('cell')} />,
  previs: p => <PrevisPanel onClose={() => p.onCloseTab('previs')} />,
  lod: p => <LodPanel onClose={() => p.onCloseTab('lod')} />,
  hkx: p => <HkxPanel clipRequest={p.clipRequest} onClipRequestHandled={p.clearClipRequest} onClose={() => p.onCloseTab('hkx')} />,
  'weapon-fit': p => <WeaponFitPanel onClose={() => p.onCloseTab('weapon-fit')} />,
} satisfies Record<string, PaneRenderer>;
