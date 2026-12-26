import { RELATION_LABELS, relationName, type ReferenceRelation } from './referenceRelations';

export default function RelationList({ relations, onGoTo }: {
  relations: ReferenceRelation[];
  onGoTo: (relation: ReferenceRelation) => void;
}) {
  return (
    <div className="cell-relations" aria-label="Reference relations">
      <div className="cell-relations-title">Relations</div>
      {relations.map(r => (
        <div className="cell-stat cell-relation" key={`${r.kind}:${r.formKey}:${r.keyword?.formKey ?? ''}`}>
          <span>{RELATION_LABELS[r.kind]}{r.keyword ? ` (${r.keyword.editorId || r.keyword.formKey})` : ''}</span>
          <strong title={r.formKey}>{relationName(r)}</strong>
          <button
            className="papyrus-copy"
            disabled={r.missing}
            title={r.missing ? 'This reference is not in the load order' : 'Select it and move the camera to it'}
            onClick={() => onGoTo(r)}
          >
            Go to
          </button>
        </div>
      ))}
    </div>
  );
}
