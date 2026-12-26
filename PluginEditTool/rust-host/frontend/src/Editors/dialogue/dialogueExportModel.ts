export interface DialogueExportResult { plugin: string; text: string; rows: number; missingVoice: number }
export interface DialogueImportResult {
  applied: number; unchanged: number; errors: string[]; staged: boolean; issues: { line: number; message: string }[];
}
export interface VoiceLine {
  infoFormKey: string; response: number; topic: string; speaker: string; voiceType: string; text: string;
  fuzPath: string; wavPath: string; fuzFound: boolean; wavFound: boolean; lipFound: boolean;
}
export interface LipResult { fileName: string; lipBase64: string; frames: number; seconds: number; durationSource: string }

export const parseHost = <T,>(raw: string | object): T => (typeof raw === 'string' ? JSON.parse(raw) : raw) as T;

export const voiceFound = (line: VoiceLine): boolean => line.fuzFound || (line.wavFound && line.lipFound);
