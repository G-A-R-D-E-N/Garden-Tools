const POSE_MARK = '#pose:';

export const posedModelPath = (path: string, poseKey: string): string => `${path}${POSE_MARK}${poseKey}`;

export function sourceModelPath(path: string): string {
  const at = path.indexOf(POSE_MARK);
  return at < 0 ? path : path.slice(0, at);
}
