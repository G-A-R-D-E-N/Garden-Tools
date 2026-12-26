import { useState, type FormEvent } from 'react';
import { recordEditId, type RecordStringEdits } from './useRecordStringEdits';

const EMPTY = { owner: '', formId: '', subrecord: 'FULL', index: '0', text: '' };

type Fields = typeof EMPTY;

function problem({ formId, subrecord, index, text }: Fields): string {
  if (!/^(0x)?[0-9a-f]{1,6}$/i.test(formId.trim())) return 'Enter the local FormID in hex, at most six digits.';
  if (!/^[a-z0-9_]{4}$/i.test(subrecord.trim())) return 'Enter a four character subrecord, such as FULL or DESC.';
  if (!/^\d*$/.test(index.trim())) return 'The subrecord index is a whole number.';
  return text === '' ? 'Enter the text.' : '';
}

export function LocalizationRecordEdits({ plugin, records, disabled }: {
  plugin: string;
  records: RecordStringEdits;
  disabled: boolean;
}) {
  const [fields, setFields] = useState<Fields>(EMPTY);
  const [error, setError] = useState('');
  const set = (name: keyof Fields) => (e: { target: { value: string } }) => setFields({ ...fields, [name]: e.target.value });

  const submit = (e: FormEvent) => {
    e.preventDefault();
    if (disabled) return;
    const found = problem(fields);
    setError(found);
    if (found) return;
    records.stage({
      recordPlugin: fields.owner.trim() || plugin,
      localId: Number.parseInt(fields.formId.trim().replace(/^0x/i, ''), 16),
      subrecord: fields.subrecord.trim().toUpperCase(),
      index: Number(fields.index.trim() || '0'),
      text: fields.text,
    });
    setFields({ ...fields, formId: '', text: '' });
  };

  return (
    <details className="localization-records">
      <summary>{`Record text edits${records.edits.length > 0 ? ` (${records.edits.length} staged)` : ''}`}</summary>
      <form className="localization-actions" onSubmit={submit}>
        <input type="text" aria-label="Record plugin" value={fields.owner} onChange={set('owner')} placeholder={plugin || 'Record plugin'} />
        <input type="text" aria-label="Local FormID (hex)" value={fields.formId} onChange={set('formId')} placeholder="Local FormID (hex)" />
        <input type="text" aria-label="Subrecord" value={fields.subrecord} onChange={set('subrecord')} />
        <input type="text" aria-label="Subrecord index" value={fields.index} onChange={set('index')} />
        <input type="text" aria-label="Record text" value={fields.text} onChange={set('text')} placeholder="Record text" />
        <button type="submit" disabled={disabled}>Stage record edit</button>
      </form>
      {error && <div className="papyrus-banner error"><span className="papyrus-banner-text">{error}</span></div>}
      {records.edits.length > 0 && (
        <div className="localization-staged">
          <table className="localization-table">
            <thead>
              <tr><th>Record</th><th>Subrecord</th><th>Text</th><th></th></tr>
            </thead>
            <tbody>
              {records.edits.map(edit => {
                const id = recordEditId(edit);
                return (
                  <tr key={`${id}:${edit.subrecord}:${edit.index}`}>
                    <td>{id}</td>
                    <td>{`${edit.subrecord}[${edit.index}]`}</td>
                    <td className="localization-text">{edit.text}</td>
                    <td className="localization-actions-cell">
                      <button aria-label={`Drop record edit ${id} ${edit.subrecord}`} onClick={() => records.remove(edit)} disabled={disabled}>Drop</button>
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
          <div className="localization-actions">
            <button onClick={records.apply} disabled={disabled}>Apply record edits</button>
          </div>
        </div>
      )}
    </details>
  );
}
