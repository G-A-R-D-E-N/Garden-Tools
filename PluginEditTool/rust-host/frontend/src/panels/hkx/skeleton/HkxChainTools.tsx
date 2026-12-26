import { useState } from 'react';
import { Link2 } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import type { HkxChainSources } from './hkxChainClient';
import { ChainView, CheckView, SubgraphView } from './HkxChainResults';
import HkxSourceOverrideFields from './HkxSourceOverrideFields';
import { NO_OVERRIDES, sourcesOf, type SourceOverrides } from './sourceOverrides';
import { useChainRequests } from './useChainRequests';

const DEFAULT_LIMIT = '2000';
const LABELS = { data: 'Chain Data folder', mo2: 'Chain MO2 instance folder', profile: 'Chain MO2 profile' };

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
  initialPath?: string;
}

export default function HkxChainTools({
  host,
  disabled,
  defaultDataFolder = '',
  defaultMo2Instance = '',
  initialPath = '',
}: Props) {
  const [hkxPathOverride, setHkxPathOverride] = useState<string | null>(null);
  const hkxPath = hkxPathOverride ?? initialPath;
  const setHkxPath = (next: string) => setHkxPathOverride(next);
  const [overrides, setOverrides] = useState<SourceOverrides>(NO_OVERRIDES);
  const [limit, setLimit] = useState(DEFAULT_LIMIT);
  const [subgraphId, setSubgraphId] = useState('');

  const sources: HkxChainSources = sourcesOf(overrides, defaultDataFolder, defaultMo2Instance);
  const requests = useChainRequests({ host, hkxPath, sources, limit, subgraphId });
  const { chain, check, subgraph, notice, error, followChain, checkProject, readId } = requests;
  const hasSources = sources.dataFolder !== '' || sources.mo2Folder !== '';
  const off = disabled || requests.busy;
  const needsPath = !hkxPath.trim() || !hasSources;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Link2 size={13} /> Project chain</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Project HKX path</span>
          <input value={hkxPath} disabled={off} aria-label="Chain project hkx"
                 placeholder="Data-relative .hkx below meshes, e.g. Actors/Foo/Foo.hkx"
                 onChange={e => setHkxPath(e.target.value)} />
        </div>
        <HkxSourceOverrideFields overrides={overrides} onChange={setOverrides} labels={LABELS} off={off}
                                 defaultDataFolder={defaultDataFolder} defaultMo2Instance={defaultMo2Instance} />
        <div className="hkx-field">
          <span className="hkx-field-label">Check file limit</span>
          <input value={limit} disabled={off} aria-label="Check file limit"
                 placeholder="Most behaviour files to check (the host lowers a limit above its maximum)"
                 onChange={e => setLimit(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void followChain()}>
            Follow chain
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject()}>
            Check project
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject('csv')}>
            Report CSV
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject('html')}>
            Report HTML
          </button>
        </div>
      </div>

      {chain ? <ChainView chain={chain} /> : null}
      {check ? <CheckView check={check} reportText={requests.reportText} /> : null}

      <div className="hkx-tool-header"><Link2 size={13} /> Crash subgraph id</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Subgraph ID</span>
          <input value={subgraphId} disabled={off} aria-label="Crash subgraph id"
                 placeholder="Decimal id from the crash log, typed here"
                 onChange={e => setSubgraphId(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !subgraphId.trim() || !hasSources}
                  onClick={() => void readId()}>
            Read subgraph
          </button>
        </div>
        <div className="hkx-tool-note">
          Type the decimal id from the crash log. A crash log is not read here, and the animation offset and per-weapon lines are not shown.
        </div>
      </div>

      {subgraph ? <SubgraphView subgraph={subgraph} /> : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
