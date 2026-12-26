import { useRef, useState } from 'react';
import type { StringsHost } from '../../core/backend';
import type { TranslationFilter } from './translationModel';
import { useTranslation } from './useTranslation';
import { TranslationActions, TranslationBody } from './TranslationViews';

const LANGUAGES = ['en', 'de', 'it', 'es', 'esmx', 'fr', 'pl', 'ptbr', 'cn', 'ru', 'ja'];

interface Props {
  strings: StringsHost;
  plugin: string;
  language: string;
  onDirty: (dirty: boolean) => void;
}

export default function TranslationGrid({ strings, plugin, language, onDirty }: Props) {
  const t = useTranslation({ strings, plugin, language, onDirty });
  const [filter, setFilter] = useState<TranslationFilter>('all');
  const [search, setSearch] = useState('');
  const importRef = useRef<HTMLInputElement>(null);
  const { source, setSource, target, setTarget, busy, needsSave } = t;
  const locked = t.editCount > 0;

  return (
    <>
      <div className="localization-toolbar">
        <select aria-label="Source language" value={source} onChange={e => setSource(e.target.value)} disabled={busy || locked || needsSave}>
          {LANGUAGES.map(l => <option key={l} value={l}>{l}</option>)}
        </select>
        <select aria-label="Target language" value={target} onChange={e => setTarget(e.target.value)} disabled={busy || locked || needsSave}>
          {LANGUAGES.map(l => <option key={l} value={l}>{l}</option>)}
        </select>
        <select aria-label="Filter rows" value={filter} onChange={e => setFilter(e.target.value as TranslationFilter)}>
          <option value="all">All</option>
          <option value="untranslated">Untranslated</option>
          <option value="changed">Changed</option>
        </select>
        <div className="localization-search">
          <input aria-label="Search translations" value={search} onChange={e => setSearch(e.target.value)} placeholder="Source, target or editor ID" />
        </div>
      </div>

      <TranslationActions t={t} plugin={plugin} importRef={importRef} />

      <TranslationBody t={t} plugin={plugin} view={{ filter, search }} />
    </>
  );
}
