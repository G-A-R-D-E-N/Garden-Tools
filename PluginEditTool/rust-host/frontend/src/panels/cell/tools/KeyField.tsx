import { useState } from 'react';
import RecordPicker from '../../record/RecordPicker';

export default function KeyField(
  { label, value, refTypes, onChange }:
  { label: string; value: string; refTypes: string; onChange: (formKey: string) => void }
) {
  const [picking, setPicking] = useState(false);
  return (
    <div className="cell-tools-key">
      <span className="cell-tools-key-label">{label}</span>
      <code className="cell-tools-key-value">{value || 'none'}</code>
      <button className="papyrus-copy" onClick={() => setPicking(true)}>Choose</button>
      {value && <button className="papyrus-copy" onClick={() => onChange('')}>Clear</button>}
      {picking && (
        <RecordPicker
          title={label}
          refType={null}
          refTypes={refTypes}
          onPick={formKey => { onChange(formKey); setPicking(false); }}
          onClose={() => setPicking(false)}
        />
      )}
    </div>
  );
}
