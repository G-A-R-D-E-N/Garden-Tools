import { useEffect, useState } from 'react';
import { type ArchivePackOptions } from '../../core/backend';
import { readPackOptions } from '../archive/packOptionsModel';

const LS = (k: string, d: string) => localStorage.getItem('modExport.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('modExport.' + k, v);

export function useExportSettings() {
  const [modName, setModName] = useState(() => LS('modName', ''));
  const [outputDir, setOutputDir] = useState(() => LS('outputDir', ''));
  const [format, setFormat] = useState<'ba2' | 'loose'>(() => (LS('format', 'ba2') === 'loose' ? 'loose' : 'ba2'));
  const [packOptions, setPackOptions] = useState<ArchivePackOptions>(() => {
    const saved = readPackOptions(k => localStorage.getItem('modExport.pack.' + k));
    return localStorage.getItem('modExport.pack.compression') === null && LS('compress', '1') === '0'
      ? { ...saved, compression: 'none' }
      : saved;
  });
  const [overwrite, setOverwrite] = useState(() => LS('overwrite', '0') === '1');
  const [autoSavePlugins, setAutoSavePlugins] = useState(true);
  const [autoCompileScripts, setAutoCompileScripts] = useState(true);
  const [includeSources, setIncludeSources] = useState(false);

  useEffect(() => setLS('modName', modName), [modName]);
  useEffect(() => setLS('outputDir', outputDir), [outputDir]);
  useEffect(() => setLS('format', format), [format]);
  useEffect(() => {
    setLS('pack.shareData', packOptions.shareData ? '1' : '0');
    setLS('pack.splitMb', String(packOptions.splitMb));
    setLS('pack.compression', packOptions.compression);
  }, [packOptions]);
  useEffect(() => setLS('overwrite', overwrite ? '1' : '0'), [overwrite]);

  return {
    modName, setModName, outputDir, setOutputDir, format, setFormat, packOptions, setPackOptions,
    overwrite, setOverwrite, autoSavePlugins, setAutoSavePlugins,
    autoCompileScripts, setAutoCompileScripts, includeSources, setIncludeSources,
  };
}

export type ExportSettings = ReturnType<typeof useExportSettings>;
