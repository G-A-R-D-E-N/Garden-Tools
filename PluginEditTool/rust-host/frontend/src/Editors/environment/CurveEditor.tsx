import { useReadOnly } from '../readOnlyContext';
import { FieldControl } from '../record/FieldControls';
import { prettyLabel, type Field } from '../record/recordModel';
import { curvesOf } from './curveModel';
import type { RecordEditor } from '../record/useRecordEditor';

export default function CurveEditor({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const curves = curvesOf(snap);
  const listPath = (prefix: string) => `${snap.type}\\${prefix}Interpolators`;
  const find = (base: string, index: number): Field | undefined => snap.fields.find(f => f.base === base && f.index === index);
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  if (curves.length === 0) return <div className="rec-muted">This record has no time curves.</div>;
  return (
    <div className="rec-curves">
      {curves.map(curve => {
        const title = `${prettyLabel(curve.prefix)} curve`;
        return (
          <fieldset key={curve.prefix} className="rec-curve">
            <legend>{title} ({curve.keys.length} {curve.keys.length === 1 ? 'key' : 'keys'})</legend>
            {curve.keys.map(index => (
              <div key={index} className="rec-row">
                <span className="rec-label">Key {index + 1}</span>
                {curve.members.map(({ suffix, base }) => {
                  const field = find(base, index);
                  const name = `${title} key ${index + 1} ${suffix.toLowerCase()}`;
                  return field ? <label key={base}><span className="rec-muted">{suffix}</span>{' '}
                    <FieldControl field={field} title={name} readOnly={readOnly} onSet={onSet} /></label> : null;
                })}
                <button type="button" className="sidebar-action-btn" disabled={readOnly || curve.keys.length < 2}
                  aria-label={`Remove ${title} key ${index + 1}`}
                  onClick={() => void editor.edit(b => b.RemoveElement(editor.plugin, editor.formKey, `${listPath(curve.prefix)}[${index}]`), true)}>Remove</button>
              </div>
            ))}
            <button type="button" className="sidebar-action-btn" disabled={readOnly} aria-label={`Add ${title} key`}
              onClick={() => void editor.edit(b => b.AddElement(editor.plugin, editor.formKey, listPath(curve.prefix), 'Element'), true)}>Add key</button>
          </fieldset>
        );
      })}
    </div>
  );
}
