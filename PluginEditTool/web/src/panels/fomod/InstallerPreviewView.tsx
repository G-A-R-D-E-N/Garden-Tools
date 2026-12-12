import { useEffect, useMemo, useState } from 'react';
import type { FomodHost, FomodModuleConfig, FomodPlugin } from '../../core/hosts/fomod';
import { ImagePreview } from './FomodParts';
import { choose, contextFromPlugins, initialState, installPlan, walkInstaller, type InstallerState } from './installerPreview';

const GROUP_HINTS: Record<string, string> = {
  SelectExactlyOne: 'Choose one',
  SelectAtLeastOne: 'Choose at least one',
  SelectAtMostOne: 'Choose at most one',
  SelectAll: 'All are installed',
  SelectAny: 'Choose any',
};

export default function InstallerPreviewView({ config, host, folder }: {
  config: FomodModuleConfig;
  host: FomodHost;
  folder: string;
}) {
  const [activeText, setActiveText] = useState('');
  const ctx = useMemo(
    () => contextFromPlugins(activeText.split(',').map(name => name.trim()).filter(Boolean)),
    [activeText],
  );
  const [state, setState] = useState<InstallerState>(() => initialState(config, ctx));
  const [position, setPosition] = useState(0);
  const [focus, setFocus] = useState<FomodPlugin | null>(null);

  useEffect(() => {
    setState(initialState(config, ctx));
    setPosition(0);
    setFocus(null);
  }, [config, ctx]);

  const view = walkInstaller(config, state, ctx);
  const index = Math.min(position, view.steps.length);
  const step = view.steps[index];

  const activeInput = (
    <label className="fomod-field">
      <span className="fomod-field-label">Active plugins</span>
      <input aria-label="Active plugins" value={activeText} placeholder="Comma separated, for example Base.esp"
        onChange={event => setActiveText(event.target.value)} />
    </label>
  );

  if (!step) {
    const plan = installPlan(config, state, ctx);
    return (
      <section className="fomod-preview" aria-label="Installer preview">
        {activeInput}
        <h3>Ready to install</h3>
        <p className="fomod-muted">{plan.length} entries would be installed, lowest priority first.</p>
        <ul className="fomod-plan">
          {plan.map((entry, i) => (
            <li key={i}>
              <code>{entry.source}{entry.destination !== entry.source ? ` -> ${entry.destination}` : ''}</code>
              <span className="fomod-muted"> {entry.folder ? 'folder' : 'file'}, {entry.origin}</span>
            </li>
          ))}
        </ul>
        {Object.keys(view.flags).length > 0 && (
          <p className="fomod-muted">Flags set: {Object.entries(view.flags).map(([k, v]) => `${k}=${v}`).join(', ')}</p>
        )}
        <div className="fomod-row">
          {view.steps.length > 0 && <button type="button" onClick={() => setPosition(view.steps.length - 1)}>Back</button>}
          <button type="button" onClick={() => { setState(initialState(config, ctx)); setPosition(0); }}>Restart</button>
        </div>
      </section>
    );
  }

  const detail = focus ?? step.groups[0]?.options[0]?.plugin ?? null;
  return (
    <section className="fomod-preview" aria-label="Installer preview">
      {activeInput}
      <h3>{step.name || 'Unnamed step'} <span className="fomod-muted">({index + 1} of {view.steps.length})</span></h3>
      <div className="fomod-preview-body">
        <div>
          {step.groups.map(group => {
            const radio = group.group.type === 'SelectExactlyOne';
            return (
              <fieldset className="fomod-group" key={group.index}>
                <legend>{group.group.name} <span className="fomod-muted">{GROUP_HINTS[group.group.type] ?? ''}</span></legend>
                {group.options.map(option => (
                  <label className="fomod-option" key={option.index} onMouseEnter={() => setFocus(option.plugin)}>
                    <input type={radio ? 'radio' : 'checkbox'} name={`group-${step.index}-${group.index}`}
                      checked={option.selected} disabled={option.locked}
                      onFocus={() => setFocus(option.plugin)}
                      onChange={event => setState(choose(config, state, ctx, step.index, group.index, option.index, event.target.checked))} />
                    {option.plugin.name}
                    {option.type !== 'Optional' && <span className="fomod-badge">{option.type}</span>}
                  </label>
                ))}
                {group.problem && <div className="fomod-error">{group.problem}</div>}
              </fieldset>
            );
          })}
        </div>
        {detail && (
          <aside className="fomod-detail" aria-label="Option details">
            <strong>{detail.name}</strong>
            <p>{detail.description}</p>
            <ImagePreview host={host} folder={folder} path={detail.image} />
          </aside>
        )}
      </div>
      <div className="fomod-row">
        <button type="button" disabled={index === 0} onClick={() => setPosition(index - 1)}>Back</button>
        <button type="button" disabled={!step.valid} onClick={() => setPosition(index + 1)}>
          {index === view.steps.length - 1 ? 'Finish' : 'Next'}
        </button>
      </div>
    </section>
  );
}
