import { useEffect, useRef, useState } from 'react';
import type { VoiceHost } from '../../core/hosts/voice';
import { bridgeErrorText } from '../../core/errors';
import { planBulk } from './chainModel';
import { useStored, useTask } from './voiceHooks';
import { PathField, StatusLine } from './voiceShared';

export default function BulkProcess({ voice, chain, overwrite }: { voice: VoiceHost; chain: string; overwrite: boolean }) {
  const [input, setInput] = useStored('bulkInput', '');
  const [output, setOutput] = useStored('bulkOutput', '');
  const [progress, setProgress] = useState('');
  const [failures, setFailures] = useState<string[]>([]);
  const cancelled = useRef(false);
  const { busy, status, run } = useTask();

  useEffect(() => {
    cancelled.current = false;
    return () => { cancelled.current = true; };
  }, []);

  const start = () => run(async () => {
    cancelled.current = false;
    setFailures([]);
    setProgress('');
    const listed = await voice.ListAudioFiles(input.trim(), output.trim());
    const { jobs, skipped } = planBulk(listed.files, output.trim(), listed.resolvedOutDir);
    const failed = [...skipped];
    setFailures(failed);
    let done = 0;
    for (const [index, job] of jobs.entries()) {
      if (cancelled.current) break;
      setProgress(`${index + 1} / ${jobs.length}: ${job.relative}`);
      try {
        await voice.ProcessFile(job.source, chain, job.output, overwrite);
        done++;
      } catch (e) {
        failed.push(`${job.relative}: ${bridgeErrorText(e)}`);
        setFailures([...failed]);
      }
    }
    setProgress('');
    return [
      `${cancelled.current ? 'Cancelled' : 'Finished'}: ${done} of ${listed.files.length} files processed, ${failed.length} failed or skipped.`,
      listed.truncated ? 'The folder listing was cut short.' : '',
    ].filter(Boolean).join(' ');
  });

  return (
    <section className="voice-section" aria-label="Bulk processing">
      <h4>Bulk processing</h4>
      <PathField label="Input folder" value={input} onChange={setInput} browse={{ kind: 'folder', title: 'Select the folder to process' }} />
      <PathField label="Bulk output folder" value={output} onChange={setOutput} browse={{ kind: 'folder', title: 'Select the output folder' }} />
      <div className="voice-actions">
        <button type="button" className="audio-run" disabled={busy || !input.trim() || !output.trim()} onClick={start}>Process folder</button>
        {busy && <button type="button" className="sidebar-action-btn" onClick={() => { cancelled.current = true; }}>Cancel</button>}
      </div>
      {progress && <div className="voice-muted">{progress}</div>}
      <StatusLine status={status} />
      {failures.length > 0 && <ul className="voice-failures">{failures.map(f => <li key={f}>{f}</li>)}</ul>}
    </section>
  );
}
