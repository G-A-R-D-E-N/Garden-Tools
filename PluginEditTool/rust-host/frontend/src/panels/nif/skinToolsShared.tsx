import type { NifHost } from '../../core/backend';

export interface SkinToolProps {
  nif: NifHost;
  nifPath: string;
  shapes: { id: number; name: string }[];
  disabled: boolean;
  expectedSource?: string;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  onBusyChange?: (busy: boolean) => void;
}

export const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

export const boneOptions = (bones: string[]) =>
  bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>);
