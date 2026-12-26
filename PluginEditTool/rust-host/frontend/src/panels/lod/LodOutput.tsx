import NifViewport from '../nif/NifViewport';
import type { NifGeo } from '../nif/nifGeo';
import { verifyProblems, type LodCandidates, type LodGenerateReport, type LodVerifyReport } from './lodClient';

function ObjectDrops({ report }: { report: LodGenerateReport }) {
  return (
    <div className="lod-drops" aria-label="Object drops">
      <div className="lod-drops-title">
        {report.objectDrops.reduce((sum, drop) => sum + drop.count, 0)} object(s) skipped, by reason
      </div>
      {report.objectDrops.map(drop => (
        <div key={drop.reason} className="lod-drop-row" title={drop.reason}>
          <span>{drop.reason}</span>
          <span>{drop.count}</span>
        </div>
      ))}
    </div>
  );
}

function FailedTextures({ report }: { report: LodGenerateReport }) {
  return (
    <div className="lod-drops" aria-label="Failed textures">
      <div className="lod-drops-title">Texture maps that failed</div>
      {report.textures.filter(texture => texture.status === 'failed').map(texture => (
        <div key={`${texture.world}:${texture.map}`} className="lod-drop-row" title={texture.error}>
          <span>{texture.world}</span>
          <span>{texture.map}</span>
        </div>
      ))}
    </div>
  );
}

function GenerateRows({ report }: { report: LodGenerateReport }) {
  return (
    <div className="lod-report" aria-label="Generate report">
      {report.tiles.length === 0 ? <div className="lod-empty">The writer produced no tiles.</div>
        : report.tiles.map(tile => (
          <div key={`${tile.world}:${tile.kind}:${tile.level}:${tile.x}:${tile.y}`}
               className={`lod-report-row ${tile.status}`}
               title={tile.error || `${tile.bytes} byte(s)`}>
            <span>{tile.status}</span>
            <span>{tile.world}</span>
            <span>{tile.kind}</span>
            <span>{tile.level}</span>
            <span>{tile.x},{tile.y}</span>
            <span>{tile.bytes} B</span>
          </div>
        ))}
    </div>
  );
}

export function LodGenerateViews({ report }: { report: LodGenerateReport }) {
  return (
    <>
      {report.objectDrops.length > 0 && <ObjectDrops report={report} />}
      {report.textures.some(texture => texture.status === 'failed') && <FailedTextures report={report} />}
      <GenerateRows report={report} />
    </>
  );
}

export function LodVerifyRows({ verify }: { verify: LodVerifyReport }) {
  if (verifyProblems(verify).length === 0 && !verify.textures.some(texture => texture.state !== 'ok')) return null;
  return (
    <div className="lod-drops" aria-label="Verify rows">
      <div className="lod-drops-title">Tiles and maps that need action</div>
      {verifyProblems(verify).map(tile => (
        <div key={`${tile.world}:${tile.kind}:${tile.level}:${tile.x}:${tile.y}`} className="lod-drop-row lod-drop-row-3"
             title={`${tile.local} / ledger ${tile.ledger}`}>
          <span>{tile.world}</span>
          <span>{tile.kind} {tile.level} {tile.x},{tile.y}</span>
          <span>{tile.state}</span>
        </div>
      ))}
      {verify.textures.filter(texture => texture.state !== 'ok').map(texture => (
        <div key={`${texture.world}:${texture.map}`} className="lod-drop-row lod-drop-row-3" title={`ledger ${texture.ledger}`}>
          <span>{texture.world}</span>
          <span>{texture.map}</span>
          <span>{texture.state}</span>
        </div>
      ))}
    </div>
  );
}

export function LodCandidateSkips({ candidates }: { candidates: LodCandidates }) {
  return (
    <div className="lod-drops" aria-label="Candidate skips">
      <div className="lod-drops-title">Object(s) that cannot enter object LOD at this level, by reason</div>
      {candidates.skipped.map(skip => (
        <div key={skip.reason} className="lod-drop-row" title={skip.reason}>
          <span>{skip.reason}</span>
          <span>{skip.count}</span>
        </div>
      ))}
    </div>
  );
}

export function LodViewport({ geo }: { geo: NifGeo | null }) {
  return (
    <div className="lod-viewport">
      {geo ? (
        <NifViewport data={geo} wireframe={false} textured={false} />
      ) : (
        <div className="lod-empty">
          Select a tile, then preview it to render the exact NIF the writer produces.
        </div>
      )}
    </div>
  );
}

export function LodLog({ log }: { log: string[] }) {
  return (
    <div className="lod-log">
      {log.length === 0 ? <div className="lod-empty">No runs yet.</div>
        : log.map((line, i) => (
          <div key={i} className={`lod-log-row ${line.includes('✗') ? 'err' : 'ok'}`}>{line}</div>
        ))}
    </div>
  );
}
