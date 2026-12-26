import { useState } from 'react';

export const readLS = (k: string, d: string) => localStorage.getItem('audio.' + k) ?? d;
const LSB = (k: string, d: boolean) => { const v = localStorage.getItem('audio.' + k); return v === null ? d : v === '1'; };
export const setLS = (k: string, v: string | boolean) => localStorage.setItem('audio.' + k, typeof v === 'boolean' ? (v ? '1' : '0') : v);

export interface Field<T = string> { value: T; set: (next: T) => void }

function useField(key: string, fallback: string): Field {
  const [value, setValue] = useState(() => readLS(key, fallback));
  return { value, set: next => { setValue(next); setLS(key, next); } };
}

function useFlag(key: string, fallback: boolean): Field<boolean> {
  const [value, setValue] = useState(() => LSB(key, fallback));
  return { value, set: next => { setValue(next); setLS(key, next); } };
}

export function useAudioForm() {
  return {
    xwmSource: useField('xwmSource', ''),
    xwmOutput: useField('xwmOutput', ''),
    bitrate: useField('bitrate', '0'),
    decSource: useField('decSource', ''),
    decOutput: useField('decOutput', ''),
    decFormat: useField('decFormat', 'wav'),
    fuzAudioSource: useField('fuzAudioSource', ''),
    fuzLip: useField('fuzLip', ''),
    fuzOutput: useField('fuzOutput', ''),
    fuzNoLip: useFlag('fuzNoLip', false),
    extSource: useField('extSource', ''),
    extXwmOut: useField('extXwmOut', ''),
    extLipOut: useField('extLipOut', ''),
    extAlsoWav: useFlag('extAlsoWav', true),
    lipSource: useField('lipSource', ''),
    lipText: useField('lipText', ''),
    lipSeconds: useField('lipSeconds', ''),
    lipOutput: useField('lipOutput', ''),
  };
}

export type AudioForm = ReturnType<typeof useAudioForm>;
