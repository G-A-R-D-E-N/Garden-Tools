export interface HkxBone {
  name: string;
  parent: number;
  translation: [number, number, number];
  rotation: [number, number, number, number];
  scale: [number, number, number];
}
export interface HkxSkeleton { name: string; bones: HkxBone[]; }
export interface HkxPose { duration: number; frame_count: number; bones: HkxBone[]; }
export type HkxPoseSpace = 'local' | 'model';
export interface HkxPoseBoth { duration: number; frame_count: number; local: HkxBone[]; model: HkxBone[]; }
export type HkxSkeletonMatch = 'match' | 'mismatch' | 'unverified';
export interface HkxClipInfo {
  duration: number;
  frame_count: number;
  skeleton_name: string;
  original_skeleton_name: string;
  skeleton_match: HkxSkeletonMatch;
}

export interface HkxAnnotationEntry { time: number; text: string; }
export interface HkxAnnotationTrack { name: string; entries: HkxAnnotationEntry[]; }
export interface HkxAnimationInspect {
  class_name: string;
  kind: string;
  duration: number;
  frame_count: number;
  track_count: number;
  annotation_track_count: number;
  annotation_count: number;
  object_count: number;
  annotations: HkxAnnotationTrack[];
  frame_duration?: number;
  track_name_source?: 'none' | 'explicit' | 'sibling' | 'embedded';
  track_name_skeleton?: string;
  tracks?: { index: number; name?: string; samples: number; translation_animated: boolean; rotation_animated: boolean; scale_animated: boolean }[];
  track?: { index: number; frames: number; shown: number; truncated: boolean; translations: number[]; rotations: number[]; scales: number[] };
}

export interface HkxHost {
  Skeleton(skeletonPath: string): Promise<HkxSkeleton | HkxPose | string>;
  LoadClip(skeletonPath: string, animationPath: string): Promise<HkxClipInfo | string>;
  Pose(skeletonPath: string, animationPath: string, time: number, space: HkxPoseSpace): Promise<HkxSkeleton | HkxPose | string>;
  PoseBoth(skeletonPath: string, animationPath: string, time: number): Promise<HkxPoseBoth | string>;
  InspectAnimation(animationPath: string, track?: number | null, limit?: number | null, skeletonPath?: string): Promise<HkxAnimationInspect | string>;
}
