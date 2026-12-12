import { useState } from 'react';
import RecordPicker from '../../record/RecordPicker';

export default function LinkField({ label, value, title, refTypes, disabled, required = false, onChange }: {
  label: string;
  value: string | null;
  title: string;
  refTypes: string;
  disabled: boolean;
  required?: boolean;
  onChange: (formKey: string | null) => void;
}) {
  const [picking, setPicking] = useState(false);
  return (
    <div className="ref-edit-field">
      <span>{label}</span>
      <span className="ref-link-field">
        <span className="ref-lock-key">{value ?? 'None'}</span>
        <button className="papyrus-copy" disabled={disabled} onClick={() => setPicking(true)}>{`Pick ${label.toLowerCase()}`}</button>
        {!required && (
          <button className="papyrus-copy" disabled={disabled || value === null} onClick={() => onChange(null)}>
            {`Clear ${label.toLowerCase()}`}
          </button>
        )}
      </span>
      {picking && (
        <RecordPicker
          title={title}
          refType={refTypes.split(',')[0]}
          refTypes={refTypes}
          onPick={(formKey) => { onChange(formKey); setPicking(false); }}
          onClose={() => setPicking(false)}
        />
      )}
    </div>
  );
}
