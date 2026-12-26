import { useState } from 'react';
import { SlidersHorizontal } from 'lucide-react';
import { EditorTabPanel, EditorTabs } from '../../Editors/EditorTabs';
import { readInfluences, type RemapData } from './skinToolsClient';
import type { SkinToolProps } from './skinToolsShared';
import { useWeightRun } from './useWeightRun';
import { BrushTab, RemapTab, SlidersTab, TransferTab, type WeightContext } from './WeightToolTabs';

type WeightTab = 'brush' | 'transfer' | 'remap' | 'sliders';

const WEIGHT_TABS = [
  { id: 'brush', label: 'Brush' },
  { id: 'transfer', label: 'Transfer' },
  { id: 'remap', label: 'Remap' },
  { id: 'sliders', label: 'Sliders' },
];

export default function NifWeightTools(props: SkinToolProps) {
  const { nif, nifPath, shapes, disabled, expectedSource = '' } = props;
  const [tab, setTab] = useState<WeightTab>('brush');
  const [block, setBlock] = useState(-1);
  const [bones, setBones] = useState<string[]>([]);
  const [bone, setBone] = useState(0);
  const [locked, setLocked] = useState<number[]>([]);
  const [remap, setRemap] = useState<RemapData | null>(null);
  const [problems, setProblems] = useState<string[]>([]);
  const { busy, notice, setNotice, error, run, finish } = useWeightRun(props);

  const pickShape = (next: number) => {
    setBlock(next);
    setRemap(null);
    setProblems([]);
    setBones([]);
    if (next < 0) return;
    void run(async () => {
      const read = await readInfluences(nif, nifPath, next, 0);
      setBones(read.bones);
      setBone(value => (value < read.bones.length ? value : 0));
      setLocked(current => current.filter(index => index < read.bones.length));
    });
  };

  const idle = disabled || busy || block < 0;
  const ctx: WeightContext = { nif, nifPath, block, expectedSource, disabled, busy, idle, run, finish, setNotice };

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><SlidersHorizontal size={12} /> Weight tools</span>
        <select className="nif-in" value={block} disabled={disabled || busy} aria-label="Weight tools shape"
                onChange={e => pickShape(Number(e.target.value))}>
          <option value={-1}>Select a shape…</option>
          {shapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
        </select>
      </div>
      <EditorTabs ariaLabel="Weight tools" idPrefix="weight" tabs={WEIGHT_TABS} active={tab}
                  onChange={id => setTab(id as WeightTab)} />

      <EditorTabPanel id="brush" idPrefix="weight" active={tab === 'brush'}>
        <BrushTab ctx={ctx} bones={bones} bone={bone} setBone={setBone} locked={locked} setLocked={setLocked} />
      </EditorTabPanel>

      <EditorTabPanel id="transfer" idPrefix="weight" active={tab === 'transfer'}>
        <TransferTab ctx={ctx} />
      </EditorTabPanel>

      <EditorTabPanel id="remap" idPrefix="weight" active={tab === 'remap'}>
        <RemapTab ctx={ctx} remap={remap} setRemap={setRemap} problems={problems} setProblems={setProblems} />
      </EditorTabPanel>

      <EditorTabPanel id="sliders" idPrefix="weight" active={tab === 'sliders'}>
        <SlidersTab ctx={ctx} />
      </EditorTabPanel>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
    </div>
  );
}
