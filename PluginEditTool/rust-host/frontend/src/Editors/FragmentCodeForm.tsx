import { useState } from 'react';
import HelpTip from './help/HelpTip';
import ReadOnlyFieldset from './ReadOnlyFieldset';
import './FragmentCodeForm.css';

export interface FragmentFolders {
  outputDir: string;
  importsDir: string;
}

export interface FragmentBinding {
  script: string;
  function: string;
}

export interface FragmentSlot {
  id: string;
  label: string;
  functionName: string;
  bound?: FragmentBinding;
}

export interface FragmentWrite extends FragmentFolders {
  slot: string;
  scriptName: string;
  code: string;
  kmyQuest: string;
}

interface Props {
  slots: FragmentSlot[];
  initialSlot: string;
  defaultScript: string;
  owner: string;
  placeholder: string;
  helpTopic: string;
  folders: FragmentFolders;
  onFolders: (folders: FragmentFolders) => void;
  write: ((fragment: FragmentWrite) => Promise<boolean>) | null;
  noKmyQuest?: boolean;
}

const boundScript = (slots: FragmentSlot[]): string | undefined => slots.find(slot => slot.bound)?.bound?.script;

export default function FragmentCodeForm({
  slots, initialSlot, defaultScript, owner, placeholder, helpTopic, folders, onFolders, write, noKmyQuest = false,
}: Props) {
  const [slotId, setSlotId] = useState(initialSlot);
  const [scriptName, setScriptName] = useState(() => boundScript(slots) ?? defaultScript);
  const [code, setCode] = useState('');
  const [kmyQuest, setKmyQuest] = useState('');
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');

  const slot = slots.find(entry => entry.id === slotId) ?? slots[0];
  const ready = !!write && !!slot && !busy && scriptName.trim() !== '' && folders.outputDir.trim() !== ''
    && folders.importsDir.trim() !== '' && code.trim() !== '';

  const submit = async () => {
    if (!write || !slot) return;
    setBusy(true);
    setResult('');
    const name = scriptName.trim();
    try {
      const ok = await write({ slot: slot.id, scriptName: name, code, kmyQuest: noKmyQuest ? '' : kmyQuest.trim(), ...folders });
      if (ok) setResult(`Wrote ${slot.functionName} in script ${name}. Save the plugin to keep the change.`);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="fragment-form" aria-label="Write fragment code">
      <div className="fragment-row">
        <label>Fragment <select aria-label="Fragment" value={slot?.id ?? ''} onChange={e => setSlotId(e.target.value)}>
          {slots.map(entry => <option key={entry.id} value={entry.id}>{entry.label}</option>)}
        </select></label>
        <HelpTip topicId={helpTopic} />
      </div>
      {slot && (
        <p className="fragment-note">
          {slot.bound ? `This replaces ${slot.bound.function} in ${slot.bound.script}.` : `This adds ${slot.functionName} to the ${owner}.`}
        </p>
      )}
      <p className="fragment-note">The script files are written to the output folder at once. Undo or Discard puts them back; quitting without saving or discarding leaves them there. If a later write is then refused, delete the two files the message names.</p>
      <div className="fragment-row">
        <label>Script name <input type="text" aria-label="Fragment script name" value={scriptName}
          onChange={e => setScriptName(e.target.value)} /></label>
      </div>
      <div className="fragment-row">
        <label>Script output folder <input type="text" aria-label="Fragment output folder" value={folders.outputDir}
          onChange={e => onFolders({ ...folders, outputDir: e.target.value })} /></label>
      </div>
      <div className="fragment-row">
        <label>Imports folder <input type="text" aria-label="Fragment imports folder" value={folders.importsDir}
          onChange={e => onFolders({ ...folders, importsDir: e.target.value })} /></label>
      </div>
      <label>Papyrus code <textarea aria-label="Fragment code" rows={8} spellCheck={false} value={code}
        placeholder={placeholder} onChange={e => setCode(e.target.value)} /></label>
      {!noKmyQuest && <div className="fragment-row">
        <label>kmyQuest type <input type="text" aria-label="Fragment kmyQuest type" value={kmyQuest}
          placeholder="Leave empty if the code does not use kmyQuest" onChange={e => setKmyQuest(e.target.value)} /></label>
      </div>}
      <div className="fragment-row">
        <ReadOnlyFieldset>
          <button type="button" disabled={!ready} onClick={() => void submit()}>Write fragment</button>
        </ReadOnlyFieldset>
      </div>
      {result && <p className="fragment-note" role="status">{result}</p>}
    </div>
  );
}
