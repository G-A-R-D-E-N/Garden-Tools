












import { useCallback, useRef, useState, type ReactNode } from 'react';
import PluginTargetDialog, { type TargetRequest, type TargetResult } from './PluginTargetDialog';
import PluginCompareDialog, { type CompareRequest } from './PluginCompareDialog';
import PluginMergeDialog, { type MergeRequest } from './PluginMergeDialog';
import MergeOrderDialog, { type MergeOrderRequest } from './MergeOrderDialog';
import CheckErrorsDialog from './CheckErrorsDialog';
import type { CheckErrorsRequest } from './checkErrors';
import './PluginTargetDialog.css';

import { DialogContext, withSuffix, type DialogApi, type ConfirmRequest, type PromptRequest } from './useDialogs';
import { withActiveFile } from './activeFile';

type Pending =
  | { kind: 'confirm'; req: ConfirmRequest }
  | { kind: 'prompt'; req: PromptRequest }
  | { kind: 'plugin'; req: TargetRequest }
  | { kind: 'compare'; req: CompareRequest }
  | { kind: 'merge'; req: MergeRequest }
  | { kind: 'mergeOrder'; req: MergeOrderRequest }
  | { kind: 'checkErrors'; req: CheckErrorsRequest };

export function DialogProvider({ children }: { children: ReactNode }) {
  const [pending, setPending] = useState<Pending | null>(null);
  const resolver = useRef<((v: unknown) => void) | null>(null);

  const open = useCallback(<T,>(p: Pending) => new Promise<T>(resolve => {
    resolver.current = resolve as (v: unknown) => void;
    setPending(p);
  }), []);

  const settle = useCallback((value: unknown) => {
    setPending(null);
    resolver.current?.(value);
    resolver.current = null;
  }, []);

  const api: DialogApi = {
    confirm: req => open<boolean>({ kind: 'confirm', req }),
    prompt: req => open<string | null>({ kind: 'prompt', req }),
    pickPlugin: req => open<TargetResult | null>({ kind: 'plugin', req: withActiveFile(req) }),
    compare: req => open<void>({ kind: 'compare', req }),
    mergePlugins: req => open<string | null>({ kind: 'merge', req }),
    pickMergeOrder: req => open<string[] | null>({ kind: 'mergeOrder', req }),
    checkErrors: req => open<void>({ kind: 'checkErrors', req }),
  };

  return (
    <DialogContext.Provider value={api}>
      {children}
      {pending?.kind === 'confirm' && (
        <ConfirmDialog req={pending.req} onResolve={v => settle(v)} />
      )}
      {pending?.kind === 'prompt' && (
        <PromptDialog req={pending.req} onResolve={v => settle(v)} />
      )}
      {pending?.kind === 'plugin' && (
        <PluginTargetDialog request={pending.req} onResolve={v => settle(v)} />
      )}
      {pending?.kind === 'compare' && (
        <PluginCompareDialog req={pending.req} onClose={() => settle(undefined)} />
      )}
      {pending?.kind === 'merge' && (
        <PluginMergeDialog req={pending.req} onClose={v => settle(v)} />
      )}
      {pending?.kind === 'mergeOrder' && (
        <MergeOrderDialog req={pending.req} onResolve={v => settle(v)} />
      )}
      {pending?.kind === 'checkErrors' && (
        <CheckErrorsDialog req={pending.req} onClose={() => settle(undefined)} />
      )}
    </DialogContext.Provider>
  );
}

function ConfirmDialog({ req, onResolve }: { req: ConfirmRequest; onResolve: (v: boolean) => void }) {
  return (
    <div className="ptd-overlay" onClick={() => onResolve(false)}>
      <div
        className="ptd-modal glass-panel ptd-modal-sm" role="dialog" aria-modal="true" aria-label={req.title}
        onClick={e => e.stopPropagation()}
        onKeyDown={e => {
          if (e.key === 'Escape') { e.stopPropagation(); onResolve(false); }
          if (e.key === 'Enter') {
            const button = (e.target as HTMLElement).closest('button');
            if (button && !button.classList.contains('ptd-btn-danger') && !button.classList.contains('ptd-btn-primary')) return;
            e.preventDefault();
            onResolve(true);
          }
        }}
        tabIndex={-1}
        ref={el => el?.focus()}
      >
        <div className="ptd-header"><span className="ptd-title">{req.title}</span></div>
        { }
        <div className="ptd-desc ptd-desc-block">{req.message}</div>
        <div className="ptd-actions">
          <span className="ptd-keys">Enter to confirm, Esc to cancel</span>
          <button className="ptd-btn" onClick={() => onResolve(false)}>{req.cancelLabel ?? 'Cancel'}</button>
          <button
            className={`ptd-btn ${req.danger ? 'ptd-btn-danger' : 'ptd-btn-primary'}`}
            onClick={() => onResolve(true)}
          >
            {req.confirmLabel ?? 'OK'}
          </button>
        </div>
      </div>
    </div>
  );
}

function PromptDialog({ req, onResolve }: { req: PromptRequest; onResolve: (v: string | null) => void }) {
  const [typed, setValue] = useState(req.defaultValue ?? '');
  const [suffix, setSuffix] = useState(req.suffixes?.[0] ?? '');
  const value = req.suffixes ? withSuffix(typed, suffix, req.suffixes) : typed;
  const error = req.validate ? req.validate(value) : null;
  const ok = () => { if (!error) onResolve(value); };
  return (
    <div className="ptd-overlay" onClick={() => onResolve(null)}>
      <div
        className="ptd-modal glass-panel ptd-modal-sm" role="dialog" aria-modal="true" aria-label={req.title}
        onClick={e => e.stopPropagation()}
        onKeyDown={e => {
          if (e.key === 'Escape') { e.stopPropagation(); onResolve(null); }
          if (e.key === 'Enter' && !error) { e.preventDefault(); ok(); }
        }}
      >
        <div className="ptd-header"><span className="ptd-title">{req.title}</span></div>
        {req.description && <div className="ptd-desc">{req.description}</div>}
        <label className="ptd-extra">
          <span>{req.label}</span>
          <input
            autoFocus
            value={typed}
            placeholder={req.placeholder}
            onChange={e => setValue(e.target.value)}
            onFocus={e => e.currentTarget.select()}
          />
        </label>
        {req.suffixes && (
          <label className="ptd-extra">
            <span>Type</span>
            <select value={suffix} onChange={e => setSuffix(e.target.value)}>
              {req.suffixes.map(s => <option key={s} value={s}>{s}</option>)}
            </select>
          </label>
        )}
        {error && <div className="ptd-note ptd-note-warn">{error}</div>}
        <div className="ptd-actions">
          <span className="ptd-keys">Enter to confirm, Esc to cancel</span>
          <button className="ptd-btn" onClick={() => onResolve(null)}>Cancel</button>
          <button className="ptd-btn ptd-btn-primary" onClick={ok} disabled={!!error}>
            {req.confirmLabel ?? 'OK'}
          </button>
        </div>
      </div>
    </div>
  );
}
