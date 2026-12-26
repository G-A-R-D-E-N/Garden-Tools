import { ArrowDown, ArrowUp, Plus, Trash2 } from 'lucide-react';
import type { FomodModuleConfig } from '../../core/hosts/fomod';
import { type FomodEdits, type Sel, emptyGroup, emptyPlugin, emptyStep, moveItem, removeAt } from './fomodModel';

const sameSel = (a: Sel, b: Sel) => JSON.stringify(a) === JSON.stringify(b);

function RowButtons({ label, count, index, move, remove }: {
  label: string;
  count: number;
  index: number;
  move: (delta: number) => void;
  remove: () => void;
}) {
  return (
    <span className="fomod-row-buttons">
      <button type="button" aria-label={`Move ${label} up`} disabled={index === 0} onClick={() => move(-1)}><ArrowUp size={12} /></button>
      <button type="button" aria-label={`Move ${label} down`} disabled={index === count - 1} onClick={() => move(1)}><ArrowDown size={12} /></button>
      <button type="button" aria-label={`Delete ${label}`} onClick={remove}><Trash2 size={12} /></button>
    </span>
  );
}

export default function FomodTree({ config, sel, setSel, edits }: {
  config: FomodModuleConfig;
  sel: Sel;
  setSel: (sel: Sel) => void;
  edits: FomodEdits;
}) {
  const { editModule, editStep, editGroup } = edits;
  const node = (target: Sel, text: string) => (
    <button type="button" className="fomod-node" aria-pressed={sameSel(sel, target)} onClick={() => setSel(target)}>{text}</button>
  );
  return (
    <nav className="fomod-tree" aria-label="Installer tree">
      {node({ kind: 'info' }, 'Mod info')}
      {node({ kind: 'module' }, 'Installer settings and required files')}
      {config.steps.map((step, s) => (
        <div className="fomod-tree-step" key={s}>
          <div className="fomod-tree-line">
            {node({ kind: 'step', s }, step.name || `Step ${s + 1}`)}
            <RowButtons label={`step ${s + 1}`} count={config.steps.length} index={s}
              move={delta => { editModule(m => ({ ...m, steps: moveItem(m.steps, s, delta) })); setSel({ kind: 'step', s: s + delta }); }}
              remove={() => { editModule(m => ({ ...m, steps: removeAt(m.steps, s) })); setSel({ kind: 'module' }); }} />
          </div>
          {step.groups.map((group, g) => (
            <div className="fomod-tree-group" key={g}>
              <div className="fomod-tree-line">
                {node({ kind: 'group', s, g }, group.name || `Group ${g + 1}`)}
                <RowButtons label={`group ${g + 1} of step ${s + 1}`} count={step.groups.length} index={g}
                  move={delta => { editStep(s, st => ({ ...st, groups: moveItem(st.groups, g, delta) })); setSel({ kind: 'group', s, g: g + delta }); }}
                  remove={() => { editStep(s, st => ({ ...st, groups: removeAt(st.groups, g) })); setSel({ kind: 'step', s }); }} />
              </div>
              {group.plugins.map((plugin, p) => (
                <div className="fomod-tree-plugin" key={p}>
                  <div className="fomod-tree-line">
                    {node({ kind: 'plugin', s, g, p }, plugin.name || `Option ${p + 1}`)}
                    <RowButtons label={`option ${p + 1} of group ${g + 1} of step ${s + 1}`} count={group.plugins.length} index={p}
                      move={delta => { editGroup(s, g, gr => ({ ...gr, plugins: moveItem(gr.plugins, p, delta) })); setSel({ kind: 'plugin', s, g, p: p + delta }); }}
                      remove={() => { editGroup(s, g, gr => ({ ...gr, plugins: removeAt(gr.plugins, p) })); setSel({ kind: 'group', s, g }); }} />
                  </div>
                </div>
              ))}
              <button type="button" className="fomod-add" aria-label={`Add option to group ${g + 1} of step ${s + 1}`}
                onClick={() => { editGroup(s, g, gr => ({ ...gr, plugins: [...gr.plugins, emptyPlugin()] })); setSel({ kind: 'plugin', s, g, p: group.plugins.length }); }}>
                <Plus size={12} /> Option
              </button>
            </div>
          ))}
          <button type="button" className="fomod-add" aria-label={`Add group to step ${s + 1}`}
            onClick={() => { editStep(s, st => ({ ...st, groups: [...st.groups, emptyGroup()] })); setSel({ kind: 'group', s, g: step.groups.length }); }}>
            <Plus size={12} /> Group
          </button>
        </div>
      ))}
      <button type="button" className="fomod-add" onClick={() => { editModule(m => ({ ...m, steps: [...m.steps, emptyStep()] })); setSel({ kind: 'step', s: config.steps.length }); }}>
        <Plus size={12} /> Add step
      </button>
      {node({ kind: 'conditional' }, 'Conditional installs')}
      {node({ kind: 'preview' }, 'Installer preview')}
    </nav>
  );
}
