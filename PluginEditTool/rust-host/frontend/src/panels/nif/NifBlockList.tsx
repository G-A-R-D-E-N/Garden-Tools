import { useState } from 'react';
import { ChevronDown, ChevronRight, Layers, Boxes, Puzzle } from 'lucide-react';
import FieldRow from './NifFieldRow';
import type { NifTree } from './nifTree';
import type { useNifFieldEdits } from './useNifFieldEdits';

const groupIcon = (g: string) =>
  g === 'Nodes' ? <Layers size={13} /> : g === 'Shapes' ? <Boxes size={13} /> : <Puzzle size={13} />;

export default function NifBlockList({ tree, fields, onBrowseTex }: {
  tree: NifTree;
  fields: ReturnType<typeof useNifFieldEdits>;
  onBrowseTex: (id: number, key: string) => void;
}) {
  const { cur, setVal, revertField, isDirty } = fields;
  const [collapsed, setCollapsed] = useState<Record<number, boolean>>({});
  const groups = ['Nodes', 'Shapes', 'Collision', 'Extra'];
  const byGroup = groups
    .map(g => ({ g, blocks: tree.blocks.filter(b => b.group === g) }))
    .filter(x => x.blocks.length > 0);

  return (
    <>
      {byGroup.map(({ g, blocks }) => (
        <div key={g} className="nif-egroup">
          <div className="nif-egroup-head">{groupIcon(g)} {g} <span className="nif-egroup-count">{blocks.length}</span></div>
          {blocks.map(b => {
            const open = !collapsed[b.id];
            const blockDirty = b.fields.some(f => isDirty(b.id, f.key));
            return (
              <div key={b.id} className={`nif-eblock ${blockDirty ? 'dirty' : ''}`}>
                <button className="nif-eblock-head" onClick={() => setCollapsed(p => ({ ...p, [b.id]: !p[b.id] }))}>
                  {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
                  <span className="nif-eblock-name">{b.name || '(unnamed)'}</span>
                  <span className="nif-eblock-type">{b.type}</span>
                  {blockDirty && <span className="nif-dot" title="unsaved changes" />}
                </button>
                {open && (
                  <div className="nif-efields">
                    {b.fields.map(f => (
                      <FieldRow
                        key={f.key} field={f}
                        value={cur(b.id, f)} dirty={isDirty(b.id, f.key)}
                        onChange={v => setVal(b.id, f.key, v)}
                        onRevert={() => revertField(b.id, f.key)}
                        onBrowseTex={() => onBrowseTex(b.id, f.key)}
                      />
                    ))}
                  </div>
                )}
              </div>
            );
          })}
        </div>
      ))}
    </>
  );
}
