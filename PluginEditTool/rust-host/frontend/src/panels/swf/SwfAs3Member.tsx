import { useState } from 'react';
import { AlertTriangle } from 'lucide-react';
import { getSwf } from '../../core/backend';
import type { AbcBlockRow, AbcReply } from './SwfAbcPage';

const ADD_CLASS = 4;
const OPERATIONS = [
  { value: 0, label: 'Add a member', hint: 'public function name():void { }' },
  { value: 1, label: 'Replace a function', hint: 'public function name(value:int):void { }' },
  { value: 2, label: 'Remove a member', hint: 'name, or static name' },
  { value: 3, label: 'Rename a member', hint: 'oldName newName, or static oldName newName' },
  { value: ADD_CLASS, label: 'Add a class', hint: 'package my.tools { public class Name { } }' },
];

export default function SwfAs3Member({ blocks, onApplied }: {
  blocks: AbcBlockRow[];
  onApplied: (reply: AbcReply) => Promise<void>;
}) {
  const [operation, setOperation] = useState(0);
  const [target, setTarget] = useState('');
  const [source, setSource] = useState('');
  const [refusal, setRefusal] = useState('');
  const classes = blocks.flatMap(block => operation === ADD_CLASS
    ? [{ key: `${block.abc}`, abc: block.abc, index: 0, name: block.name || `ABC block ${block.abc}` }]
    : block.classes.map((name, index) => ({ key: `${block.abc}:${index}`, abc: block.abc, index, name })));
  const picked = classes.find(item => item.key === target) ?? classes[0];
  if (blocks.length === 0) return null;

  const run = async () => {
    const bridge = getSwf();
    if (!bridge || !picked) return;
    try {
      const reply = JSON.parse(await bridge.EditAbcAs3Class(picked.abc, operation, picked.index, source.trim())) as AbcReply;
      if (reply.error) { setRefusal(reply.error); return; }
      setRefusal('');
      setSource(current => (current === source ? '' : current));
      await onApplied(reply);
    } catch (caught) {
      setRefusal(caught instanceof Error ? caught.message : String(caught));
    }
  };

  return (
    <>
      <h5>Classes and members</h5>
      <select aria-label="Class change" value={operation} onChange={event => { setRefusal(''); setOperation(Number(event.target.value)); }}>
        {OPERATIONS.map(item => <option key={item.value} value={item.value}>{item.label}</option>)}
      </select>
      <select aria-label="Class to change" value={picked?.key ?? ''} onChange={event => setTarget(event.target.value)}>
        {classes.map(item => <option key={item.key} value={item.key}>{item.name}</option>)}
      </select>
      <textarea
        aria-label="ActionScript 3 class change"
        className="swf-abc-text"
        spellCheck={false}
        placeholder={OPERATIONS.find(item => item.value === operation)?.hint}
        value={source}
        onChange={event => { setRefusal(''); setSource(event.target.value); }}
      />
      <div className="swf-abc-actions">
        <button type="button" className="button button-primary" disabled={!source.trim() || !picked} onClick={() => void run()}>Apply class change</button>
      </div>
      {refusal && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {refusal}</div>}
    </>
  );
}
