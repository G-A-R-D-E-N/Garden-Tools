function readReport(raw: string): { summary: string; truncated: boolean; text: string } {
  const plain = { summary: '', truncated: false, text: raw };
  try {
    const report = JSON.parse(raw) as { findings?: unknown; limit?: unknown; truncated?: unknown } | null;
    if (!report || !Array.isArray(report.findings)) return plain;
    const count = report.findings.length;
    const truncated = report.truncated === true;
    const limit = typeof report.limit === 'number' ? ` (scan limit ${report.limit})` : '';
    const warning = truncated ? ' The list is truncated: more problems were not reported.' : '';
    return {
      summary: `${count} finding${count === 1 ? '' : 's'}${limit}.${warning}`,
      truncated,
      text: report.findings.map(String).join('\n'),
    };
  } catch {
    return plain;
  }
}

export default function BrokenRefsModal({ report, onClose }: { report: string; onClose: () => void }) {
  const { summary, truncated, text } = readReport(report);
  const fullText = summary ? `${summary}\n${text}` : text;
  return (
    <div className="broken-refs-overlay" onClick={onClose}>
      <div className="broken-refs-modal" onClick={e => e.stopPropagation()}>
        <div className="broken-refs-header">
          <span>Crash Risk Report</span>
          <div className="broken-refs-header-actions">
            <button className="sidebar-action-btn" onClick={() => navigator.clipboard.writeText(fullText)}>Copy</button>
            <button className="sidebar-action-btn" onClick={() => {
              const blob = new Blob([fullText], { type: 'text/plain' });
              const url = URL.createObjectURL(blob);
              const a = document.createElement('a');
              a.href = url;
              a.download = 'crash_risk_report.txt';
              a.click();
              URL.revokeObjectURL(url);
            }}>Export</button>
            <button className="broken-refs-close" onClick={onClose}>✕</button>
          </div>
        </div>
        {summary && <div className="broken-refs-summary" role={truncated ? 'alert' : undefined}>{summary}</div>}
        <pre className="broken-refs-body">{text}</pre>
      </div>
    </div>
  );
}
