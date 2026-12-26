import { useState } from 'react';
import { getHkx } from '../../core/backend';
import { useHkxPopoutHost } from '../../popout/useHkxPopoutHost';
import type { RagdollScene } from './skeleton/hkxRagdollScene';
import type { HkxSectionTab } from './hkxPanelParsing';
import { useHkxBehavior } from './useHkxBehavior';
import { useHkxBody } from './useHkxBody';
import { useHkxClipLoad } from './useHkxClipLoad';
import { useClipRequest, useHkxOpeners } from './useHkxOpeners';
import { useHkxAutoPaths, useHkxPaths, useHkxSettings } from './useHkxPaths';
import { useHkxPose } from './useHkxPose';
import HkxPanelView from './HkxPanelView';
import './hkxPanelStyles';

export interface HkxClipOpenRequest {
  skeleton: string;
  animation: string;
  n: number;
}

export default function HkxPanel({ onClose, clipRequest = null, onClipRequestHandled }: {
  onClose: () => void; clipRequest?: HkxClipOpenRequest | null; onClipRequestHandled?: () => void;
}) {
  const [section, setSection] = useState<HkxSectionTab>('playback');
  const { skeletonPath, setSkeletonPath, animationPath, setAnimationPath } = useHkxPaths();
  const settings = useHkxSettings();
  const [ragdollScene, setRagdollScene] = useState<RagdollScene | null>(null);
  const behavior = useHkxBehavior(settings);
  const [error, setError] = useState('');
  const bodyState = useHkxBody(setError);
  const auto = useHkxAutoPaths(skeletonPath);
  const pose = useHkxPose(setError);
  const loader = useHkxClipLoad(pose, setError);
  const { playing, setPlaying, duration, frameIndex, stepFrame } = pose;
  const { loaded } = loader;
  const stale = loaded !== null && (skeletonPath.trim() !== loaded.skeleton || animationPath.trim() !== loaded.animation);

  const changeSkeletonPath = (path: string) => { setPlaying(false); setSkeletonPath(path); };
  const changeAnimationPath = (path: string) => { setPlaying(false); setAnimationPath(path); };
  const load = (skeleton = skeletonPath, animation = animationPath) => loader.load(skeleton.trim(), animation.trim());

  useClipRequest(clipRequest, onClipRequestHandled, request => {
    setSection('playback');
    setPlaying(false);
    setSkeletonPath(request.skeleton);
    setAnimationPath(request.animation);
    void load(request.skeleton, request.animation);
  });

  const { browse, previewBehaviorClip, openSmartHkx } = useHkxOpeners({
    skeletonPath, animationPath, changeSkeletonPath, changeAnimationPath, settings, behavior, bodyState, auto, load,
    setSection, setSpeed: pose.setSpeed, setPlaying, setBusy: loader.setBusy, setError,
  });

  const clipLabel = loaded
    ? `${loaded.animation.split(/[\\/]/).pop() ?? loaded.animation}`
    : (ragdollScene ? 'Ragdoll preview' : '');
  const viewportFrameKey = loaded ? `${loaded.skeleton}|${loaded.animation}` : ragdollScene?.frameKey ?? '';
  const { popped, popError, popOut, dockBack } = useHkxPopoutHost(
    {
      bones: pose.modelBones,
      ragdoll: ragdollScene,
      reference: loader.reference,
      motion: pose.motion,
      bodySpec: bodyState.bodySpec,
      frameKey: viewportFrameKey,
      clipLabel,
      playing,
      time: pose.time,
      duration,
      frameIndex,
      frameCount: pose.clip?.frameCount ?? 0,
    },
    {
      togglePlay: () => { if (duration > 0 && !stale) setPlaying(p => !p); },
      stepFrame,
    },
  );

  const browseSkeleton = () => { void browse('Select a skeleton .hkx', changeSkeletonPath); };
  const browseAnimation = () => { void browse('Select an animation .hkx', changeAnimationPath); };
  const handleBrowseBehavior = () => { void browse('Select a Havok behavior .hkx', p => { void behavior.openBehaviorFile(p); }); };

  return (
    <HkxPanelView
      onClose={onClose} unavailable={!getHkx()} section={section} onSectionChange={setSection}
      behaviorPath={behavior.behaviorPath} onBehaviorPathChange={behavior.setBehaviorPath}
      loadedBehaviorPath={behavior.loadedBehaviorPath} animationRoot={behavior.animationRoot}
      onBrowseBehavior={handleBrowseBehavior} onOpenBehavior={path => { void behavior.openBehaviorFile(path); }}
      effectiveBehaviorModel={behavior.effectiveBehaviorModel} behaviorBaseModel={behavior.behaviorBaseModel}
      behaviorValidation={behavior.behaviorValidation} behaviorEdits={behavior.behaviorEdits}
      onQueueBehaviorEdit={behavior.queueBehaviorEdit} onDiscardBehaviorEdits={() => behavior.setBehaviorEdits([])}
      onSaveBehaviorEdits={(outPath, overwrite) => { void behavior.saveBehaviorEdits(outPath, overwrite); }}
      onPreviewBehaviorClip={clipIndex => { void previewBehaviorClip(clipIndex); }}
      behaviorBusy={behavior.behaviorBusy} behaviorNotice={behavior.behaviorNotice} behaviorError={behavior.behaviorError}
      busy={loader.busy} openSmartHkx={openSmartHkx}
      skeletonPath={skeletonPath} onSkeletonPathChange={changeSkeletonPath}
      animationPath={animationPath} onAnimationPathChange={changeAnimationPath}
      browseSkeleton={browseSkeleton} browseAnimation={browseAnimation} autoFillNote={auto.autoFillNote}
      onLoad={() => { void load(); }} onError={setError}
      skeletonInfo={loader.skeletonInfo} clipInfo={loader.clipInfo} inspect={loader.inspect} inspectError={loader.inspectError}
      body={bodyState.body} textureMisses={bodyState.textureMisses} loaded={loaded} stale={stale}
      clip={pose.clip} time={pose.time} onPlayingChange={setPlaying} playing={playing} onMoveTo={pose.moveTo}
      onStepFrame={stepFrame} duration={duration} speed={pose.speed} onSpeedChange={pose.setSpeed}
      frameIndex={frameIndex} localBones={pose.localBones} selected={loader.selected} onSelectedChange={loader.setSelected}
      bone={pose.localBones?.[loader.selected]} rig={loader.rig} activeBehaviorClip={behavior.activeBehaviorClip}
      globalDataFolder={settings.globalDataFolder} globalMo2Instance={settings.globalMo2Instance}
      onShowBody={bodyState.showBody} autoCharacterPaths={auto.autoCharacterPaths}
      autoRagdollPath={auto.autoRagdollPath} autoProjectPath={auto.autoProjectPath}
      onRagdollSceneChange={setRagdollScene} outputError={error} popError={popError} popped={popped}
      onDockBack={dockBack} onPopOut={popOut} modelBones={pose.modelBones} ragdollScene={ragdollScene}
      reference={loader.reference} motion={pose.motion} viewportFrameKey={viewportFrameKey}
    />
  );
}
