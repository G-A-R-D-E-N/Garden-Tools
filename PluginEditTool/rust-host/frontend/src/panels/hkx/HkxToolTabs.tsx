import { getHkx } from '../../core/backend';
import { EditorTabPanel } from '../../Editors/EditorTabs';
import HkxSubgraphTools from './behavior/HkxSubgraphTools';
import HkxChainTools from './skeleton/HkxChainTools';
import HkxSweepTools from './animation/HkxSweepTools';
import HkxCharacterTools from './skeleton/HkxCharacterTools';
import HkxRagdollTools from './skeleton/HkxRagdollTools';
import type { RagdollScene } from './skeleton/hkxRagdollScene';
import HkxBgsTools from './io/HkxBgsTools';
import HkxTimelineTools from './animation/HkxTimelineTools';
import HkxTrackTable from './animation/HkxTrackTable';
import HkxConvertTools from './io/HkxConvertTools';
import HkxSceneTools from './io/HkxSceneTools';
import HkxInspectTools from './io/HkxInspectTools';
import HkxGltfSavePanel from './io/HkxGltfSavePanel';
import HkxRetargetPanel from './io/HkxRetargetPanel';
import HkxGltfExportPanel from './io/HkxGltfExportPanel';
import type { ComponentProps } from 'react';

type RagdollPoseBones = ComponentProps<typeof HkxRagdollTools>['poseBones'];
type AutoCharacterPaths = ComponentProps<typeof HkxCharacterTools>['autoPaths'];

export interface HkxToolTabsProps {
  section: string;
  unavailable: boolean;
  globalDataFolder: string;
  globalMo2Instance: string;
  autoCharacterPaths: AutoCharacterPaths;
  autoRagdollPath: string;
  autoProjectPath: string;
  skeletonPath: string;
  animationPath: string;
  modelBones: RagdollPoseBones;
  setRagdollScene: (scene: RagdollScene | null) => void;
}

export function HkxToolTabs(p: HkxToolTabsProps) {
  const host = getHkx();
  const primaryPath = p.animationPath.trim() || p.skeletonPath.trim();
  return (
    <>
      <EditorTabPanel id="character" idPrefix="hkx-section" active={p.section === 'character'}>
        <div className="hkx-section-stack">
          <HkxCharacterTools host={host} disabled={p.unavailable}
            defaultDataFolder={p.globalDataFolder} defaultMo2Instance={p.globalMo2Instance}
            autoPaths={p.autoCharacterPaths} />
          <HkxRagdollTools host={host} disabled={p.unavailable} onScene={p.setRagdollScene} poseBones={p.modelBones}
            initialPath={p.autoRagdollPath} />
          <HkxSceneTools host={host} initialPath={primaryPath} disabled={p.unavailable} />
        </div>
      </EditorTabPanel>

      <EditorTabPanel id="subgraph" idPrefix="hkx-section" active={p.section === 'subgraph'}>
        <div className="hkx-section-stack">
          <HkxSubgraphTools host={host} initialPlugin="" initialDataFolder=""
            defaultDataFolder={p.globalDataFolder} defaultMo2Instance={p.globalMo2Instance} disabled={p.unavailable} />
          <HkxChainTools host={host} disabled={p.unavailable}
            defaultDataFolder={p.globalDataFolder} defaultMo2Instance={p.globalMo2Instance}
            initialPath={p.autoProjectPath || primaryPath} />
          <HkxSweepTools host={host} disabled={p.unavailable}
            defaultDataFolder={p.globalDataFolder} defaultMo2Instance={p.globalMo2Instance} />
        </div>
      </EditorTabPanel>

      <EditorTabPanel id="inspect" idPrefix="hkx-section" active={p.section === 'inspect'}>
        <div className="hkx-section-stack">
          <HkxBgsTools host={host} initialPath={primaryPath}
            skeletonPath={p.skeletonPath.trim()} animationPath={p.animationPath.trim()} disabled={p.unavailable} />
          <HkxInspectTools host={host} initialPath={primaryPath} disabled={p.unavailable} />
          <HkxTrackTable host={host} clipPath={p.animationPath.trim()} skeletonPath={p.skeletonPath.trim()} disabled={p.unavailable} />
          <HkxTimelineTools host={host} initialPath={p.animationPath.trim()} initialSkeletonPath={p.skeletonPath.trim()}
                            disabled={p.unavailable} />
        </div>
      </EditorTabPanel>

      <EditorTabPanel id="convert" idPrefix="hkx-section" active={p.section === 'convert'}>
        <div className="hkx-section-stack">
          <HkxGltfExportPanel host={host} skeletonPath={p.skeletonPath.trim()} clipPath={p.animationPath.trim()} disabled={p.unavailable} />
          <HkxGltfSavePanel host={host} skeletonPath={p.skeletonPath.trim()} templatePath={p.animationPath.trim()} disabled={p.unavailable} />
          <HkxRetargetPanel host={host} skeletonPath={p.skeletonPath.trim()} clipPath={p.animationPath.trim()} disabled={p.unavailable} />
          <HkxConvertTools host={host} initialPath={primaryPath} disabled={p.unavailable} />
        </div>
      </EditorTabPanel>
    </>
  );
}
