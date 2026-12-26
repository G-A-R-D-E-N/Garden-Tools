import { useEffect, useState } from 'react';
import type { ArchiveHost } from '../../core/backend';
import { errorText } from '../../core/errors';

export type PreviewResult =
  | { kind: 'text'; text: string; truncated: boolean; bytes: number }
  | { kind: 'image'; dataUrl: string }
  | { kind: 'none'; reason: string };

function parsePreview(raw: string): PreviewResult {
  const parsed = JSON.parse(raw) as { error?: string; kind?: string; text?: string; truncated?: boolean; bytes?: number; dataUrl?: string; reason?: string };
  if (parsed.error) throw new Error(parsed.error.replace(/^Error: /, ''));
  if (parsed.kind === 'text') return { kind: 'text', text: parsed.text ?? '', truncated: !!parsed.truncated, bytes: parsed.bytes ?? 0 };
  if (parsed.kind === 'image' && parsed.dataUrl) return { kind: 'image', dataUrl: parsed.dataUrl };
  return { kind: 'none', reason: parsed.reason ?? 'No preview for this file type' };
}

type State = { key: string; result: PreviewResult | null; error: string };

export default function ArchivePreview({ archive, archivePath, innerPath }: { archive: ArchiveHost; archivePath: string; innerPath: string }) {
  const key = `${archivePath}|${innerPath}`;
  const [state, setState] = useState<State | null>(null);

  useEffect(() => {
    let live = true;
    if (!archive.Preview) return;
    archive.Preview(archivePath, innerPath).then(
      raw => {
        if (!live) return;
        try { setState({ key, result: parsePreview(raw), error: '' }); }
        catch (e) { setState({ key, result: null, error: errorText(e) }); }
      },
      e => { if (live) setState({ key, result: null, error: errorText(e) }); },
    );
    return () => { live = false; };
  }, [archive, archivePath, innerPath, key]);

  const current = state?.key === key ? state : null;
  let body;
  if (!archive.Preview) body = <span className="archive-preview-note">Preview is not available in this build.</span>;
  else if (!current) body = <span className="archive-preview-note">Loading preview…</span>;
  else if (current.error) body = <span className="archive-preview-note archive-preview-error">{`Could not preview: ${current.error}`}</span>;
  else if (current.result?.kind === 'text') {
    body = (
      <>
        <pre className="archive-preview-text">{current.result.text}</pre>
        {current.result.truncated && <span className="archive-preview-note">{`Showing the first 64 KiB of ${current.result.bytes.toLocaleString()} bytes.`}</span>}
      </>
    );
  } else if (current.result?.kind === 'image') body = <img className="archive-preview-image" src={current.result.dataUrl} alt={`Preview of ${innerPath}`} />;
  else body = <span className="archive-preview-note">{current.result?.kind === 'none' ? current.result.reason : ''}</span>;

  return (
    <div className="archive-preview" aria-label="Entry preview">
      <div className="archive-preview-head">Preview: <span className="archive-path">{innerPath}</span></div>
      {body}
    </div>
  );
}
