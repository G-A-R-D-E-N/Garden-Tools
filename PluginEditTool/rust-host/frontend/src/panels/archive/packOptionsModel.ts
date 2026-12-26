import type { ArchivePackOptions } from '../../core/backend';

export const SPLIT_CHOICES: { mb: number; label: string }[] = [
  { mb: 0, label: 'No split' },
  { mb: 2048, label: '2 GB' },
  { mb: 4096, label: '4 GB' },
  { mb: 6144, label: '6 GB' },
  { mb: 8192, label: '8 GB' },
];

export const SPLIT_NAMING_NOTE =
  'Numbered parts (for example "MyMod - Main2.ba2") follow the "<plugin> - <suffix>" pattern the loader assumes for a plugin\'s archives. ' +
  'That is not confirmed in the game itself: if Fallout 4 skips the extra parts, list them in sResourceArchive2List in Fallout4.ini.';

export const ARCHIVE_INFO_NO_FLAGS = 'no flags';

export function readPackOptions(read: (key: string) => string | null): ArchivePackOptions {
  const mode = read('compression');
  const split = Number(read('splitMb'));
  return {
    shareData: read('shareData') !== '0',
    splitMb: SPLIT_CHOICES.some(c => c.mb === split) ? split : 0,
    compression: mode === 'all' || mode === 'none' ? mode : 'perType',
  };
}
