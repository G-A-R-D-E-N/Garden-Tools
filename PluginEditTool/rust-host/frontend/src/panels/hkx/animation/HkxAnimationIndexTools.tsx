import { useState } from 'react';
import { Search } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import HkxSourceOverrideFields from '../skeleton/HkxSourceOverrideFields';
import { NO_OVERRIDES, sourcesOf, type SourceOverrides } from '../skeleton/sourceOverrides';
import HkxAnimationActorAssets from './HkxAnimationActorAssets';
import HkxAnimationIndexFilters, { type IndexFilters } from './HkxAnimationIndexFilters';
import HkxAnimationIndexResults from './HkxAnimationIndexResults';
import { useAnimationIndex } from './useAnimationIndex';

const LABELS = { data: 'Index Data folder', mo2: 'MO2 instance folder', profile: 'MO2 profile' };
const NO_FILTERS: IndexFilters = { kind: '', project: '', race: '', character: '', query: '' };

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
  onPickSkeleton: (path: string) => void;
  onPickAnimation: (path: string) => void;
  onPickBody?: (nifPath: string, textureRoot: string) => void;
}

export default function HkxAnimationIndexTools({
  host,
  disabled,
  defaultDataFolder = '',
  defaultMo2Instance = '',
  onPickSkeleton,
  onPickAnimation,
  onPickBody,
}: Props) {
  const [overrides, setOverrides] = useState<SourceOverrides>(NO_OVERRIDES);
  const [filters, setFilters] = useState<IndexFilters>(NO_FILTERS);
  const sources = sourcesOf(overrides, defaultDataFolder, defaultMo2Instance);
  const { reply, actor, notice, error, busy, run, open, dataRoot } = useAnimationIndex(host, {
    ...sources, kind: filters.kind, project: filters.project.trim(), race: filters.race.trim(),
    character: filters.character.trim(), query: filters.query.trim(),
  });
  const off = disabled || busy;
  const showBody = onPickBody ? (file: string) => onPickBody(file, dataRoot) : undefined;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Search size={13} /> Animation index</div>
      <div className="hkx-tool-body">
        <HkxSourceOverrideFields overrides={overrides} onChange={setOverrides} labels={LABELS} off={off}
                                 defaultDataFolder={defaultDataFolder} defaultMo2Instance={defaultMo2Instance} />
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || (!sources.dataFolder && !sources.mo2Folder)}
                  onClick={() => void run({ refresh: true })}>
            Index animations
          </button>
        </div>

        <HkxAnimationIndexFilters filters={filters} onChange={setFilters} off={off} />
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !reply} onClick={() => void run({})}>
            Filter
          </button>
        </div>
      </div>

      {reply ? (
        <HkxAnimationIndexResults reply={reply} off={off} onRun={run} onOpen={open}
                                  onPickSkeleton={onPickSkeleton} onPickAnimation={onPickAnimation} />
      ) : null}

      {actor ? (
        <HkxAnimationActorAssets actor={actor} off={off} onOpen={open} onPickSkeleton={onPickSkeleton} onShowBody={showBody} />
      ) : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
