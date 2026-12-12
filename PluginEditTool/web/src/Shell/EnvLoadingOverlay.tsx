export default function EnvLoadingOverlay({ status, progress, cancelling, onCancel }: {
  status: string;
  progress: number | null;
  cancelling: boolean;
  onCancel: () => void;
}) {
  return (
    <div className="env-loading-overlay" role="alertdialog" aria-busy="true" aria-live="polite">
      <div className="env-loading-box">
        <div className="env-loading-title">Loading environment…</div>
        <div className="env-loading-msg">{status || 'Reading the load order. This can take a few seconds on a large modlist.'}</div>
        <div className="env-loading-track">
          <div
            className={`env-loading-fill ${progress === null ? 'indeterminate' : ''}`}
            style={progress === null ? undefined : { width: `${Math.max(2, Math.min(100, progress))}%` }}
          />
        </div>
        <div className="env-loading-hint">The tool is locked until this finishes or you cancel; cancelling keeps the environment that was loaded before.</div>
        <button type="button" className="env-loading-cancel" disabled={cancelling} onClick={onCancel}>
          {cancelling ? 'Cancelling…' : 'Cancel load'}
        </button>
      </div>
    </div>
  );
}
