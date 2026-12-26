import type { ComponentProps } from 'react';
import { Clock, FolderOpen, Play, X } from 'lucide-react';
import { getHkx, type HkxAnimationInspect, type HkxBone, type HkxClipInfo } from '../../core/backend';
import { EditorTabPanel, EditorTabs } from '../../Editors/EditorTabs';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import { HkxPlaybackDetails } from './HkxPlaybackDetails';
import { HkxOutputPane } from './HkxOutputPane';
import { HkxToolTabs } from './HkxToolTabs';
import HkxAnimationIndexTools from './animation/HkxAnimationIndexTools';
import { bodyTextureRoot } from './animation/useAnimationIndex';
import BgsGraphStudio from './behavior/BgsGraphStudio';
import BgsSymbolBrowser from './behavior/BgsSymbolBrowser';
import BgsClipBrowser from './behavior/BgsClipBrowser';
import {
  HKX_TABS, annotationSummary, matchNote, type ClipHandle, type HkxSectionTab,
} from './hkxPanelParsing';

type PlaybackProps = ComponentProps<typeof HkxPlaybackDetails>;
type OutputProps = ComponentProps<typeof HkxOutputPane>;
type ToolTabsProps = ComponentProps<typeof HkxToolTabs>;
type GraphProps = ComponentProps<typeof BgsGraphStudio>;

export interface HkxPanelViewProps {
  onClose: () => void;
  unavailable: boolean;
  section: HkxSectionTab;
  onSectionChange: (section: HkxSectionTab) => void;
  behaviorPath: string;
  loadedBehaviorPath: string;
  animationRoot: string | null;
  onBehaviorPathChange: GraphProps['onChangeBehaviorPath'];
  onBrowseBehavior: GraphProps['onBrowseBehavior'];
  onOpenBehavior: GraphProps['onOpenBehavior'];
  effectiveBehaviorModel: GraphProps['model'];
  behaviorBaseModel: GraphProps['baseModel'];
  behaviorValidation: GraphProps['validation'];
  behaviorEdits: GraphProps['edits'];
  onQueueBehaviorEdit: GraphProps['onQueueEdit'];
  onDiscardBehaviorEdits: GraphProps['onDiscardEdits'];
  onSaveBehaviorEdits: GraphProps['onSaveEdits'];
  onPreviewBehaviorClip: (clipIndex: number) => void;
  behaviorBusy: boolean;
  behaviorNotice: string;
  behaviorError: string;
  busy: boolean;
  openSmartHkx: (given?: string) => Promise<void>;
  skeletonPath: string;
  onSkeletonPathChange: (path: string) => void;
  animationPath: string;
  onAnimationPathChange: (path: string) => void;
  browseSkeleton: () => void;
  browseAnimation: () => void;
  autoFillNote: string;
  onLoad: () => void;
  onError: (message: string) => void;
  skeletonInfo: string;
  clipInfo: HkxClipInfo | null;
  inspect: HkxAnimationInspect | null;
  inspectError: string;
  body: OutputProps['body'];
  textureMisses: string[];
  loaded: ClipHandle | null;
  stale: boolean;
  clip: PlaybackProps['clip'];
  time: number;
  onPlayingChange: PlaybackProps['setPlaying'];
  playing: boolean;
  onMoveTo: PlaybackProps['moveTo'];
  onStepFrame: PlaybackProps['stepFrame'];
  duration: number;
  speed: number;
  onSpeedChange: PlaybackProps['setSpeed'];
  frameIndex: number;
  localBones: PlaybackProps['localBones'];
  selected: number;
  onSelectedChange: PlaybackProps['setSelected'];
  bone: PlaybackProps['bone'];
  rig: PlaybackProps['rig'];
  activeBehaviorClip: number | null;
  globalDataFolder: string;
  globalMo2Instance: string;
  onShowBody: (nifPath: string, textureRoot: string) => void;
  autoCharacterPaths: ToolTabsProps['autoCharacterPaths'];
  autoRagdollPath: string;
  autoProjectPath: string;
  onRagdollSceneChange: ToolTabsProps['setRagdollScene'];
  outputError: string;
  popError: string;
  popped: boolean;
  onDockBack: OutputProps['dockBack'];
  onPopOut: OutputProps['popOut'];
  modelBones: HkxBone[] | null;
  ragdollScene: OutputProps['ragdollScene'];
  reference: OutputProps['reference'];
  motion: OutputProps['motion'];
  viewportFrameKey: OutputProps['viewportFrameKey'];
}

function HkxClipLoader({
  busy, unavailable, openSmartHkx, skeletonPath, onError, autoFillNote, onSkeletonPathChange, browseSkeleton,
  animationPath, onAnimationPathChange, browseAnimation, onLoad, skeletonInfo, clipInfo, inspect,
  inspectError, body, textureMisses, loaded, stale,
}: Pick<HkxPanelViewProps,
  'busy' | 'unavailable' | 'openSmartHkx' | 'skeletonPath' | 'onError' | 'autoFillNote' |
  'onSkeletonPathChange' | 'browseSkeleton' | 'animationPath' | 'onAnimationPathChange' | 'browseAnimation' |
  'onLoad' | 'skeletonInfo' | 'clipInfo' | 'inspect' | 'inspectError' | 'body' | 'textureMisses' | 'loaded' |
  'stale'>) {
  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-body">
        <button
          className="papyrus-run hkx-load-btn"
          disabled={busy || unavailable}
          onClick={() => { void openSmartHkx(); }}
          title="Open any .hkx file and auto-fill skeleton, animation, body mesh, and related paths"
        >
          <FolderOpen size={14} /> Open HKX File…
        </button>
        <DataFilePicker extensions={['.hkx']} kind="HKX" disabled={busy || unavailable} defaultOpen={!skeletonPath} onError={onError}
          onOpen={file => openSmartHkx(file.diskPath)} />
        {autoFillNote && <div className="nif-geo-info">{autoFillNote}</div>}
        <label className="papyrus-field">
          <span>Skeleton (.hkx)</span>
          <div className="papyrus-input-row">
            <input value={skeletonPath} onChange={e => onSkeletonPathChange(e.target.value)} placeholder="Path to a skeleton .hkx" />
            <button className="sidebar-action-btn" disabled={unavailable}
              onClick={browseSkeleton}>Browse…</button>
          </div>
        </label>
        <label className="papyrus-field">
          <span>Animation (.hkx)</span>
          <div className="papyrus-input-row">
            <input value={animationPath} onChange={e => onAnimationPathChange(e.target.value)} placeholder="Path to an animation .hkx" />
            <button className="sidebar-action-btn" disabled={unavailable}
              onClick={browseAnimation}>Browse…</button>
          </div>
        </label>
        <button className="papyrus-run hkx-load-btn" onClick={onLoad}
          disabled={busy || unavailable || !skeletonPath.trim() || !animationPath.trim()}>
          <Play size={14} /> {busy ? 'Loading…' : 'Load clip'}
        </button>
        {skeletonInfo && <div className="nif-geo-info">{skeletonInfo}</div>}
        {clipInfo && <div className={clipInfo.skeleton_match === 'match' ? 'nif-geo-info' : 'papyrus-warn'}>{matchNote(clipInfo)}</div>}
        {inspect && <div className="nif-geo-info">{inspect.kind} · {inspect.track_count} tracks · annotations {inspect.annotation_count}</div>}
        {inspect && inspect.annotation_count > 0 && <div className="nif-geo-info">{annotationSummary(inspect)}</div>}
        {inspectError && <div className="papyrus-warn">Clip inspection failed: {inspectError}</div>}
        {body && textureMisses.length > 0 && (
          <div className="papyrus-warn">
            {textureMisses.length} body texture(s) were not found under the Data folder and are shown untextured (loose textures in other MO2 mods are not searched): {textureMisses.join(', ')}
          </div>
        )}
        {loaded && <div className="nif-geo-info">Loaded {loaded.skeleton} + {loaded.animation}</div>}
        {stale && <div className="papyrus-warn">Paths changed since load. The preview still shows the loaded pair; click Load clip to update it.</div>}
      </div>
    </div>
  );
}

function HkxBehaviorBody({
  section, onSectionChange, behaviorPath, onBehaviorPathChange, onBrowseBehavior, onOpenBehavior,
  effectiveBehaviorModel, behaviorBaseModel, behaviorValidation, behaviorEdits, onQueueBehaviorEdit,
  onDiscardBehaviorEdits, onSaveBehaviorEdits, onPreviewBehaviorClip, unavailable, behaviorBusy,
  behaviorNotice, behaviorError, animationPath, loadedBehaviorPath, animationRoot,
}: Pick<HkxPanelViewProps,
  'section' | 'onSectionChange' | 'behaviorPath' | 'onBehaviorPathChange' | 'onBrowseBehavior' |
  'onOpenBehavior' | 'effectiveBehaviorModel' | 'behaviorBaseModel' | 'behaviorValidation' |
  'behaviorEdits' | 'onQueueBehaviorEdit' | 'onDiscardBehaviorEdits' | 'onSaveBehaviorEdits' |
  'onPreviewBehaviorClip' | 'unavailable' | 'behaviorBusy' | 'behaviorNotice' | 'behaviorError' | 'animationPath' | 'loadedBehaviorPath' | 'animationRoot'>) {
  return (
    <div className="papyrus-body" style={{ flexDirection: 'column', gap: 8, padding: 10 }}>
      <EditorTabs ariaLabel="HKX tool sections" idPrefix="hkx-section" tabs={HKX_TABS} active={section}
                  onChange={id => onSectionChange(id as HkxSectionTab)} />
      <div style={{ flex: 1, minHeight: 0 }}>
        {section === 'graph' ? (
          <BgsGraphStudio
            behaviorPath={behaviorPath}
            loadedBehaviorPath={loadedBehaviorPath}
            animationRoot={animationRoot}
            onChangeBehaviorPath={onBehaviorPathChange}
            onBrowseBehavior={onBrowseBehavior}
            onOpenBehavior={onOpenBehavior}
            model={effectiveBehaviorModel}
            baseModel={behaviorBaseModel}
            validation={behaviorValidation}
            edits={behaviorEdits}
            onQueueEdit={onQueueBehaviorEdit}
            onDiscardEdits={onDiscardBehaviorEdits}
            onSaveEdits={onSaveBehaviorEdits}
            onPreviewClip={onPreviewBehaviorClip}
            pickedAnimation={animationPath}
            busy={behaviorBusy}
            disabled={unavailable}
            notice={behaviorNotice}
            error={behaviorError}
          />
        ) : (
          <BgsSymbolBrowser
            model={effectiveBehaviorModel}
            onQueueEdit={onQueueBehaviorEdit}
            disabled={unavailable || behaviorBusy}
          />
        )}
      </div>
    </div>
  );
}

export default function HkxPanelView({
  onClose, unavailable, section, onSectionChange,
  behaviorPath, onBehaviorPathChange, onBrowseBehavior, onOpenBehavior, loadedBehaviorPath, animationRoot,
  effectiveBehaviorModel, behaviorBaseModel, behaviorValidation, behaviorEdits,
  onQueueBehaviorEdit, onDiscardBehaviorEdits, onSaveBehaviorEdits,
  onPreviewBehaviorClip, behaviorBusy, behaviorNotice, behaviorError,
  busy, openSmartHkx, skeletonPath, onSkeletonPathChange, animationPath,
  onAnimationPathChange, browseSkeleton, browseAnimation, autoFillNote, onLoad,
  onError, skeletonInfo, clipInfo, inspect, inspectError, body, textureMisses,
  loaded, stale, clip, time, onPlayingChange, playing, onMoveTo, onStepFrame,
  duration, speed, onSpeedChange, frameIndex, localBones, selected,
  onSelectedChange, bone, rig, activeBehaviorClip, globalDataFolder,
  globalMo2Instance, onShowBody, autoCharacterPaths, autoRagdollPath,
  autoProjectPath, onRagdollSceneChange, outputError, popError, popped,
  onDockBack, onPopOut, modelBones, ragdollScene, reference, motion,
  viewportFrameKey,
}: HkxPanelViewProps) {
  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel nif-modal-wide" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Clock size={16} /> Animation (HKX)</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">HKX bridge not available -- run the desktop app (not the browser dev server).</div>}

        {section === 'graph' || section === 'symbols' ? (
          <HkxBehaviorBody
            section={section} onSectionChange={onSectionChange} behaviorPath={behaviorPath}
            onBehaviorPathChange={onBehaviorPathChange} onBrowseBehavior={onBrowseBehavior} onOpenBehavior={onOpenBehavior}
            effectiveBehaviorModel={effectiveBehaviorModel} behaviorBaseModel={behaviorBaseModel}
            behaviorValidation={behaviorValidation} behaviorEdits={behaviorEdits} onQueueBehaviorEdit={onQueueBehaviorEdit}
            onDiscardBehaviorEdits={onDiscardBehaviorEdits} onSaveBehaviorEdits={onSaveBehaviorEdits}
            onPreviewBehaviorClip={onPreviewBehaviorClip} unavailable={unavailable} behaviorBusy={behaviorBusy}
            behaviorNotice={behaviorNotice} behaviorError={behaviorError} animationPath={animationPath}
            loadedBehaviorPath={loadedBehaviorPath} animationRoot={animationRoot}
          />
        ) : (
        <div className="papyrus-body hkx-body">
          <div className="papyrus-form hkx-form">
            <EditorTabs ariaLabel="HKX tool sections" idPrefix="hkx-section" tabs={HKX_TABS} active={section}
                        onChange={id => onSectionChange(id as HkxSectionTab)} />

            <div className="hkx-sidebar-scroll">
              <EditorTabPanel id="playback" idPrefix="hkx-section" active={section === 'playback'}>
                <div className="hkx-section-stack">
                  <HkxClipLoader
                    busy={busy} unavailable={unavailable} openSmartHkx={openSmartHkx} skeletonPath={skeletonPath} onError={onError}
                    autoFillNote={autoFillNote} onSkeletonPathChange={onSkeletonPathChange} browseSkeleton={browseSkeleton}
                    animationPath={animationPath} onAnimationPathChange={onAnimationPathChange} browseAnimation={browseAnimation}
                    onLoad={onLoad} skeletonInfo={skeletonInfo} clipInfo={clipInfo} inspect={inspect} inspectError={inspectError}
                    body={body} textureMisses={textureMisses} loaded={loaded} stale={stale}
                  />

                  <HkxPlaybackDetails
                    clip={clip} time={time} setPlaying={onPlayingChange} playing={playing} moveTo={onMoveTo}
                    stepFrame={onStepFrame} duration={duration} stale={stale} speed={speed} setSpeed={onSpeedChange}
                    frameIndex={frameIndex} localBones={localBones} selected={selected} setSelected={onSelectedChange}
                    bone={bone} rig={rig}
                  />

                  <BgsClipBrowser
                    model={effectiveBehaviorModel}
                    activeClipIndex={activeBehaviorClip}
                    onSelectClip={onPreviewBehaviorClip}
                    onLiveSpeedChange={onSpeedChange}
                    onQueueEdit={onQueueBehaviorEdit}
                    disabled={unavailable || busy}
                  />

                  <HkxAnimationIndexTools host={getHkx()} disabled={unavailable}
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance}
                    onPickSkeleton={onSkeletonPathChange} onPickAnimation={onAnimationPathChange}
                    onPickBody={(nif, dataRoot) => onShowBody(nif, bodyTextureRoot(nif, dataRoot))} />
                </div>
              </EditorTabPanel>

              <HkxToolTabs
                section={section} unavailable={unavailable}
                globalDataFolder={globalDataFolder} globalMo2Instance={globalMo2Instance}
                autoCharacterPaths={autoCharacterPaths} autoRagdollPath={autoRagdollPath}
                autoProjectPath={autoProjectPath} skeletonPath={skeletonPath} animationPath={animationPath}
                modelBones={modelBones} setRagdollScene={onRagdollSceneChange}
              />
            </div>
          </div>

          <HkxOutputPane
            error={outputError} popError={popError} popped={popped} dockBack={onDockBack} popOut={onPopOut}
            modelBones={modelBones} ragdollScene={ragdollScene} body={body} reference={reference}
            motion={motion} viewportFrameKey={viewportFrameKey} unavailable={unavailable}
          />
        </div>
        )}
      </div>
    </div>
  );
}
