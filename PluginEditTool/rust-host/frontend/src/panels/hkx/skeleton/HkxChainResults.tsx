import {
  describeFileProblems, describeSubgraphId, isCleanCheck,
  type HkxChainLink, type HkxProjectChain, type HkxProjectCheck, type HkxSubgraphIdReply,
} from './hkxChainClient';
import Lines from './HkxLines';

const linkLine = (link: HkxChainLink) =>
  `${link.role}: ${link.declared}` +
  (link.blocked ? ' (blocked, outside meshes)' : link.exists ? ` (from ${link.source})` : ' (missing)') +
  (link.note ? `, ${link.note}` : '');

export function ChainView({ chain }: { chain: HkxProjectChain }) {
  return (
    <>
      <Lines label="Chain links" items={chain.links.map(linkLine)} />
      <Lines label="Chain animations" items={chain.animations.map(linkLine)} />
      <Lines label="Chain problems" items={chain.problems} warn />
      <Lines label="Chain warnings" items={chain.warnings} warn />
      <Lines label="Chain notes" items={chain.notes} warn />
    </>
  );
}

export function CheckView({ check, reportText }: { check: HkxProjectCheck; reportText: string }) {
  const clean = isCleanCheck(check);
  return (
    <>
      <div className={clean ? 'hkx-status' : 'papyrus-warn'} aria-label="Check verdict">
        {check.truncated ? `Stopped at the file limit: ${check.read} of ${check.files} file(s) read. ` : ''}
        {clean ? 'Clean' : 'Not clean'}
      </div>
      <div className="hkx-status" aria-label="Check summary">{check.summary}</div>
      <Lines label="Check chain problems" items={check.chain_problems} warn />
      <Lines label="Check chain warnings" items={check.chain_warnings} warn />
      <Lines label="Check findings"
             items={check.findings.map(f => `${f.level} ${f.code} in ${f.file}: ${f.message}`)} warn />
      <Lines label="Check file problems" items={describeFileProblems(check.report)} warn />
      <Lines label="Check notes" items={check.notes} warn />
      {reportText ? (
        <div className="hkx-field">
          <textarea readOnly rows={8} value={reportText} aria-label="Check report text" />
        </div>
      ) : null}
    </>
  );
}

export function SubgraphView({ subgraph }: { subgraph: HkxSubgraphIdReply }) {
  return (
    <>
      {subgraph.manifest ? (
        <div className="hkx-status" aria-label="Subgraph manifest">
          {subgraph.manifest.path} ({subgraph.manifest.source}): {describeSubgraphId(subgraph)}
        </div>
      ) : null}
      <Lines label="Subgraph behaviours" items={subgraph.manifest?.behavior_paths ?? []} />
      <Lines label="Subgraph unresolved animations" items={subgraph.manifest?.unresolved ?? []} warn />
      <Lines label="Subgraph notes" items={subgraph.notes} warn />
    </>
  );
}
