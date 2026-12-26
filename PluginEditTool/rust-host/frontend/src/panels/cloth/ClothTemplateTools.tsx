import { useState } from 'react';
import { errorText } from '../nif/nifPanelText';
import { readCloth, templateOp, type SimCloth } from './clothClient';
import { loadTemplates, storeTemplate } from './clothTemplates';
import type { ClothState } from './useCloth';

export default function ClothTemplateTools({ state, cloth }: { state: ClothState; cloth: SimCloth }) {
  const [templates, setTemplates] = useState(loadTemplates);
  const [name, setName] = useState('');
  const [chosen, setChosen] = useState('');
  const template = templates[chosen];

  const keep = (as: string, value: SimCloth['template']) => {
    setTemplates(storeTemplate(as, value));
    setChosen(as);
  };

  const labelFor = (key: string) => {
    const parts = key.split('::');
    if (parts.length >= 3) {
      const clothName = parts[parts.length - 1];
      const donorPath = parts[parts.length - 2];
      const file = donorPath.split(/[\\/]/).pop() || donorPath;
      return `${clothName} (${file})`;
    }
    return key;
  };

  const fromNif = async () => {
    const nif = state.nif;
    if (!nif) return;
    try {
      const donor = await nif.BrowseForFile('Select a NIF with cloth to copy settings from', 'NIF mesh (*.nif)|*.nif|All files|*.*');
      if (!donor) return;
      const source = (await readCloth(nif, donor, 0, [])).cloths[0];
      if (!source) throw new Error('That NIF has no cloth to copy settings from.');
      const projectKey = state.path || 'global';
      const key = `${projectKey}::${donor}::${source.name || 'cloth'}`;
      keep(key, source.template);
    } catch (e) {
      state.setError(errorText(e));
    }
  };

  return (
    <section className="cloth-section" aria-label="Templates">
      <h4>Templates</h4>
      <div className="cloth-row">
        <input className="nif-in" aria-label="Template name" placeholder="Template name" value={name}
               onChange={event => setName(event.target.value)} />
        <button className="sidebar-action-btn" disabled={!name.trim()}
                onClick={() => keep(name.trim(), cloth.template)}>Save this cloth's settings</button>
      </div>
      <button className="sidebar-action-btn" disabled={state.busy} onClick={() => void fromNif()}>Take settings from a NIF</button>
      <div className="cloth-row">
        <select className="nif-in" aria-label="Template" value={chosen} onChange={event => setChosen(event.target.value)}>
          <option value="">Choose a template</option>
          {Object.keys(templates).map(key => <option key={key} value={key}>{labelFor(key)}</option>)}
        </select>
        <button className="sidebar-action-btn" disabled={state.busy || !template}
                onClick={() => void state.addOps([templateOp(state.clothIndex, template)])}>Apply template</button>
      </div>
    </section>
  );
}
