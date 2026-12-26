import { useEffect, useState } from 'react';
import { errorText } from '../../core/errors';
import type { FomodChoice, FomodPlanView, FomodPlanGroup, FomodPlanOption } from '../../core/hosts/mods';
import type { ModSession } from './useModSession';

interface Props {
  session: ModSession;
  source: string;
  name: string;
  replace: boolean;
  onClose: () => void;
}

function OptionPreview({ root, option }: { root: string; option: FomodPlanOption }) {
  const [loaded, setLoaded] = useState({ from: '', uri: '' });
  const from = `${root}|${option.image}`;
  const image = loaded.from === from ? loaded.uri : '';

  useEffect(() => {
    const reader = window.chrome?.webview?.hostObjects?.fomod;
    if (!option.image || !reader) return undefined;
    let current = true;
    reader.ReadImage(root, option.image).then(
      found => { if (current) setLoaded({ from: `${root}|${option.image}`, uri: found.dataUri }); },
      () => undefined,
    );
    return () => { current = false; };
  }, [root, option.image]);

  return (
    <div className="mods-muted">
      <strong>{option.name}</strong>
      <div style={{ whiteSpace: 'pre-wrap' }}>{option.description}</div>
      {image && <img src={image} alt={option.name} style={{ maxWidth: '100%', maxHeight: 320 }} />}
    </div>
  );
}

let fomodTail: Promise<void> = Promise.resolve();

export function FomodWizard({ session, source, name, replace, onClose }: Props) {
  const { host, busy, change, state } = session;
  const [plan, setPlan] = useState<FomodPlanView | null>(null);
  const [choices, setChoices] = useState<FomodChoice[]>([]);
  const [page, setPage] = useState(0);
  const [focus, setFocus] = useState<FomodPlanOption | null>(null);
  const [problem, setProblem] = useState('');
  const [replan, setReplan] = useState<'' | 'pending' | 'failed'>('');
  const instanceDir = state?.instanceDir ?? '';
  const profile = state?.profile ?? '';

  useEffect(() => {
    let current = true;
    const opened = fomodTail.then(() => host.FomodOpen(instanceDir, profile, source));
    fomodTail = opened.then(() => undefined, () => undefined);
    opened.then(
      found => { if (current) setPlan(found); },
      error => { if (current) setProblem(errorText(error)); },
    );
    return () => {
      current = false;
      fomodTail = fomodTail.then(() => host.FomodClose()).then(() => undefined, () => undefined);
    };
  }, [host, instanceDir, profile, source]);

  const select = (step: number, group: number, options: number[]) => {
    const next = [...choices.filter(entry => entry.step !== step || entry.group !== group), { step, group, options }];
    setChoices(next);
    setProblem('');
    setReplan('pending');
    host.FomodPlan(instanceDir, profile, next).then(
      found => { setPlan(found); setReplan(''); },
      error => { setProblem(errorText(error)); setReplan('failed'); },
    );
  };

  const install = () => void change(async open => {
    const result = await host.FomodInstall(open.instanceDir, open.profile, name, replace, choices);
    onClose();
    return { text: `Installed ${result.name} (${result.files} files). Enable it in the list.`, warnings: plan?.warnings ?? [] };
  });

  const renderGroup = (step: number, group: FomodPlanGroup) => {
    const single = group.type === 'SelectExactlyOne' || group.type === 'SelectAtMostOne';
    const selected = group.options.filter(option => option.selected).map(option => option.index);
    const toggle = (index: number, on: boolean) => {
      if (single) select(step, group.index, on ? [index] : []);
      else select(step, group.index, on ? [...selected, index] : selected.filter(other => other !== index));
    };
    return (
      <fieldset key={group.index} disabled={replan === 'pending'}>
        <legend>{group.name} <span className="mods-muted">{group.type}</span></legend>
        {group.type === 'SelectAtMostOne' && (
          <label>
            <input type="radio" name={`fomod-${step}-${group.index}`} checked={selected.length === 0}
              onChange={() => select(step, group.index, [])} />
            None
          </label>
        )}
        {group.options.map(option => (
          <label key={option.index} onMouseEnter={() => setFocus(option)}>
            <input type={single ? 'radio' : 'checkbox'} name={`fomod-${step}-${group.index}`}
              checked={option.selected} disabled={option.locked} onFocus={() => setFocus(option)}
              onChange={event => toggle(option.index, event.target.checked)} />
            {option.name} {option.type !== 'Optional' && <span className="mods-muted">({option.type})</span>}
          </label>
        ))}
      </fieldset>
    );
  };

  const steps = plan?.steps ?? [];
  const at = Math.min(page, Math.max(steps.length - 1, 0));
  const step = steps[at];
  const last = at >= steps.length - 1;

  return (
    <div role="group" aria-label="FOMOD installer">
      <h4>{plan?.moduleName || 'Reading the installer…'}</h4>
      {plan?.blocked && <div className="mods-error" role="alert">{plan.blocked}</div>}
      {step && (
        <>
          <div>Step {at + 1} of {steps.length}: {step.name}</div>
          {step.groups.map(group => renderGroup(step.index, group))}
        </>
      )}
      {plan && focus && <OptionPreview root={plan.root} option={focus} />}
      {plan?.errors.map(error => <div key={error} className="mods-error">{error}</div>)}
      {plan?.warnings.map(warning => <div key={warning} className="mods-warning">{warning}</div>)}
      {problem && <div className="mods-error" role="alert">{problem}</div>}
      <div className="mods-row">
        <button type="button" disabled={at === 0} onClick={() => setPage(at - 1)}>Back</button>
        <button type="button" disabled={last} onClick={() => setPage(at + 1)}>Next</button>
        <button type="button"
          disabled={busy || replan !== '' || !name || !plan || !last || Boolean(plan.blocked) || plan.errors.length > 0 || plan.files === 0}
          onClick={install}>
          Install {plan ? `${plan.files} files` : ''}
        </button>
        <button type="button" onClick={onClose}>Cancel</button>
      </div>
    </div>
  );
}
