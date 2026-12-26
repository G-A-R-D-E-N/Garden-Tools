import { useState } from 'react';
import { Shapes } from 'lucide-react';
import { EditorTabPanel, EditorTabs } from '../../Editors/EditorTabs';
import { BoneTab, CheckTab, InfluencesTab, MirrorTab } from './SkinToolTabs';
import { useSkinEditor } from './useSkinEditor';
import type { SkinToolProps } from './skinToolsShared';

export { default as NifWeightTools } from './NifWeightTools';

type SkinTab = 'influences' | 'bone' | 'mirror' | 'check';

const TABS = [
  { id: 'influences', label: 'Influences' },
  { id: 'bone', label: 'Bone' },
  { id: 'mirror', label: 'Mirror' },
  { id: 'check', label: 'Check' },
];

export default function NifSkinTools(props: SkinToolProps) {
  const { shapes, disabled } = props;
  const [tab, setTab] = useState<SkinTab>('influences');
  const skin = useSkinEditor(props);
  const { block, setBlock, vertex, setVertex, busy, notice, error, load } = skin;

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><Shapes size={12} /> Skin tools</span>
        <select className="nif-in" value={block} disabled={disabled || busy} aria-label="Skin tools shape"
                onChange={e => { const next = Number(e.target.value); setBlock(next); void load(next, vertex); }}>
          <option value={-1}>Select a shape…</option>
          {shapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
        </select>
        <input className="nif-in nif-num" type="number" min={0} step={1} value={vertex} disabled={disabled || busy}
               aria-label="Skin tools vertex" title="Vertex index inside the selected shape"
               onChange={e => setVertex(Number(e.target.value))} />
      </div>
      <EditorTabs ariaLabel="Skin tools" idPrefix="skin" tabs={TABS} active={tab}
                  onChange={id => setTab(id as SkinTab)} />

      <EditorTabPanel id="influences" idPrefix="skin" active={tab === 'influences'}>
        <InfluencesTab skin={skin} />
      </EditorTabPanel>

      <EditorTabPanel id="bone" idPrefix="skin" active={tab === 'bone'}>
        <BoneTab skin={skin} />
      </EditorTabPanel>

      <EditorTabPanel id="mirror" idPrefix="skin" active={tab === 'mirror'}>
        <MirrorTab skin={skin} />
      </EditorTabPanel>

      <EditorTabPanel id="check" idPrefix="skin" active={tab === 'check'}>
        <CheckTab skin={skin} />
      </EditorTabPanel>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
    </div>
  );
}
