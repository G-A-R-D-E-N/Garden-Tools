import { useEffect, useState, type Dispatch, type SetStateAction } from 'react';
import { AlertTriangle } from 'lucide-react';
import { getSwf } from '../../core/backend';
import type { AbcReply } from './SwfAbcPage';

type SourceState = { key: string; text: string };

function reason(caught: unknown): string {
  return caught instanceof Error ? caught.message : String(caught);
}

export default function SwfAs3Editor({ abc, method, label, revision, drafts, setDrafts, onApplied }: {
  drafts: Record<string, string>;
  setDrafts: Dispatch<SetStateAction<Record<string, string>>>;
  abc: number;
  method: number;
  label: string;
  revision: number;
  onApplied: (reply: AbcReply) => Promise<void>;
}) {
  const key = `${abc}:${method}`;
  const [source, setSource] = useState<SourceState | null>(null);
  const [refusal, setRefusal] = useState<SourceState | null>(null);
  const loaded = source?.key === key ? source.text : null;
  const draft = drafts[key] ?? loaded ?? '';
  const dirty = drafts[key] !== undefined && drafts[key] !== loaded;

  useEffect(() => {
    const bridge = getSwf();
    if (!bridge) return;
    let live = true;
    const load = async () => {
      try {
        const reply = JSON.parse(await bridge.Decompile(abc, 'as3', 'method', method)) as { text?: string; error?: string };
        if (!live) return;
        if (reply.error) { setRefusal({ key: `${abc}:${method}`, text: reply.error }); return; }
        setSource({ key: `${abc}:${method}`, text: reply.text ?? '' });
        setRefusal(current => (current?.key === `${abc}:${method}` ? null : current));
      } catch (caught) {
        if (live) setRefusal({ key: `${abc}:${method}`, text: reason(caught) });
      }
    };
    void load();
    return () => { live = false; };
  }, [abc, method, revision]);

  const forget = () => setDrafts(all => Object.fromEntries(Object.entries(all).filter(([entry]) => entry !== key)));

  const compile = async () => {
    const bridge = getSwf();
    if (!bridge) return;
    try {
      const reply = JSON.parse(await bridge.CompileAbcAs3(abc, method, draft)) as AbcReply;
      if (reply.error) { setRefusal({ key, text: reply.error }); return; }
      setRefusal(null);
      setSource({ key, text: draft });
      setDrafts(all => (all[key] === draft
        ? Object.fromEntries(Object.entries(all).filter(([entry]) => entry !== key))
        : all));
      await onApplied(reply);
    } catch (caught) {
      setRefusal({ key, text: reason(caught) });
    }
  };

  const edit = (text: string) => {
    setRefusal(null);
    setDrafts(all => {
      if (loaded !== null && text === loaded) {
        return Object.fromEntries(Object.entries(all).filter(([entry]) => entry !== key));
      }
      return { ...all, [key]: text };
    });
  };
  const revert = () => { setRefusal(null); forget(); };

  return (
    <>
      <h5>ActionScript 3 of {label}</h5>
      <textarea
        aria-label="ActionScript 3 source"
        className="swf-abc-text"
        spellCheck={false}
        disabled={loaded === null}
        value={draft}
        onChange={event => edit(event.target.value)}
      />
      <div className="swf-abc-actions">
        <button type="button" className="button button-primary" disabled={!dirty} onClick={() => void compile()}>Compile AS3</button>
        <button type="button" className="button" disabled={!dirty} onClick={revert}>Revert source</button>
        <span className="swf-muted">Only the method body is compiled; the signature stays as it is.</span>
      </div>
      {refusal?.key === key && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {refusal.text}</div>}
    </>
  );
}
