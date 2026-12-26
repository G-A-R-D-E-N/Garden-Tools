export interface SubSegment { startIndex: number; primitives: number; parentArrayIndex: number; unused: number }
export interface Segment { startIndex: number; primitives: number; parentArrayIndex: number; subSegments: SubSegment[] }
export interface UserData { userIndex: number; boneId: number; cutOffsets: number[] }
export interface SegmentTable {
  block: number;
  name: string;
  primitives: number;
  totalSegments: number;
  segments: Segment[];
  segmentStarts: number[];
  userData: UserData[];
  ssfFile: string;
  sidecar?: { path: string; found: boolean; listed: boolean; baseBone?: string; error?: string };
  source?: string;
  ssfReported?: boolean;
}

export const MAX_UINT = 4294967295;
export const NOT_GAME_CHECKED = 'Game acceptance of a rewritten segment table is unproven: the game has not been checked against an edited table.';
export const SAVED = 'Saved to the NIF in place. ' + NOT_GAME_CHECKED;

export const isWhole = (value: number) => Number.isInteger(value) && value >= 0 && value <= MAX_UINT;
export const splitList = (text: string) => text.split(',').map(part => part.trim()).filter(part => part !== '');
export const wholeList = (text: string): number[] | null => {
  const values = splitList(text).map(Number);
  return values.every(isWhole) ? values : null;
};
export const floatList = (text: string): number[] | null => {
  const values = splitList(text).map(Number);
  return values.every(Number.isFinite) ? values : null;
};
export const errorText = (error: unknown) => (error instanceof Error ? error.message : String(error));
export const copy = (table: SegmentTable): SegmentTable => structuredClone(table);
export const hasNonFiniteCut = (table: SegmentTable) =>
  table.userData.some(user => user.cutOffsets.some(cut => !Number.isFinite(cut)));

export function tableNumbers(table: SegmentTable): number[] {
  return [
    table.primitives,
    table.totalSegments,
    ...table.segments.flatMap(segment => [
      segment.startIndex, segment.primitives, segment.parentArrayIndex,
      ...segment.subSegments.flatMap(sub => [sub.startIndex, sub.primitives, sub.parentArrayIndex, sub.unused]),
    ]),
    ...table.userData.flatMap(user => [user.userIndex, user.boneId]),
  ];
}

export function wireValue(table: SegmentTable, starts: number[], cuts: number[][]) {
  return {
    primitives: table.primitives,
    totalSegments: table.totalSegments,
    segments: table.segments.map(segment => ({
      startIndex: segment.startIndex,
      primitives: segment.primitives,
      parentArrayIndex: segment.parentArrayIndex,
      subSegments: segment.subSegments.map(sub => ({
        startIndex: sub.startIndex, primitives: sub.primitives, parentArrayIndex: sub.parentArrayIndex, unused: sub.unused,
      })),
    })),
    segmentStarts: starts,
    userData: table.userData.map((user, index) => ({ userIndex: user.userIndex, boneId: user.boneId, cutOffsets: cuts[index] })),
    ssfFile: table.ssfFile ?? '',
  };
}

export const samePath = (a: string, b: string) =>
  a.trim().replace(/\\/g, '/').toLowerCase() === b.trim().replace(/\\/g, '/').toLowerCase();

export function parseTable(raw: Partial<SegmentTable>, block: number): SegmentTable {
  return {
    block: typeof raw.block === 'number' ? raw.block : block,
    name: typeof raw.name === 'string' ? raw.name : '',
    primitives: typeof raw.primitives === 'number' ? raw.primitives : 0,
    totalSegments: typeof raw.totalSegments === 'number' ? raw.totalSegments : 0,
    segments: Array.isArray(raw.segments) ? raw.segments : [],
    segmentStarts: Array.isArray(raw.segmentStarts) ? raw.segmentStarts : [],
    userData: Array.isArray(raw.userData) ? raw.userData : [],
    ssfFile: typeof raw.ssfFile === 'string' ? raw.ssfFile : '',
    ssfReported: typeof raw.ssfFile === 'string',
    sidecar: raw.sidecar,
    source: typeof raw.source === 'string' ? raw.source : '',
  };
}

export function checkDraft(table: SegmentTable | null, draft: SegmentTable | null, startsText: string, cutTexts: string[]) {
  const starts = wholeList(startsText);
  const cuts = cutTexts.map(floatList);
  const wire = draft && starts && cuts.every(cut => cut !== null)
    ? wireValue(draft, starts, cuts as number[][]) : null;
  const numbersOk = draft ? tableNumbers(draft).every(isWhole) : false;
  const cutsLost = table !== null && hasNonFiniteCut(table);
  const ssfLost = draft !== null && !draft.ssfReported && !draft.ssfFile && draft.totalSegments > draft.segments.length;
  const valid = Boolean(draft && wire && numbersOk && !cutsLost && !ssfLost);
  return { wire, numbersOk, cutsLost, ssfLost, valid };
}
