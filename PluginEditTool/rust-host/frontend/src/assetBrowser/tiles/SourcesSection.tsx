import type { BaseObjectItem } from '../placement/baseObjects';
import type { SourceList } from '../sources/assetSources';
import { useAssetSources } from '../sources/useAssetSources';

function SourceBlock({ title, list, emptyText }: { title: string; list: SourceList | null; emptyText: string }) {
  if (!list) return null;
  return (
    <div className="ab-sources-block">
      <div className="ab-sources-title">{title}</div>
      {list.winner ? (
        <>
          <div className="ab-sources-win">
            <span className="ab-sources-tag">wins</span>
            <span className="ab-sources-name">{list.winner.label}</span>
            <span className="ab-sources-kind">{list.winner.detail}</span>
          </div>
          {list.overridden.length > 0 && (
            <>
              <div className="ab-sources-sub">Overrides</div>
              <ul className="ab-sources-list">
                {list.overridden.map((row, i) => (
                  <li key={`${row.label}:${i}`}>
                    <span className="ab-sources-name">{row.label}</span>
                    <span className="ab-sources-kind">{row.detail}</span>
                  </li>
                ))}
              </ul>
            </>
          )}
        </>
      ) : <div className="ab-sources-none">{emptyText}</div>}
    </div>
  );
}

export default function SourcesSection({ item }: { item: BaseObjectItem }) {
  const sources = useAssetSources(item);
  return (
    <section className="ab-sources" aria-label="Sources">
      {sources.loading && <div className="ab-sources-none">Checking sources...</div>}
      {!sources.loading && (
        <>
          <SourceBlock title="Record" list={sources.record} emptyText="No plugin carries this record." />
          {item.modelPath !== '' && (
            <SourceBlock title="Model" list={sources.model} emptyText="Not found in loose files or archives." />
          )}
          {sources.error && <div role="alert" className="ab-sources-none">Source lookup failed: {sources.error}</div>}
        </>
      )}
    </section>
  );
}
