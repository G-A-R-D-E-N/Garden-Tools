import type { ImageBatchResult } from '../../core/backend';

export default function BatchSummary({ result }: { result: ImageBatchResult }) {
  return (
    <>
      <div className="archive-meta">
        {result.files.toLocaleString()} images found: {result.written.toLocaleString()} written,{' '}
        {result.skipped.toLocaleString()} skipped, {result.failed.length.toLocaleString()} failed
      </div>
      {result.failed.map((failure, index) => (
        <div key={`${failure.input}|${index}`} className="archive-meta image-tools-failure">{failure.input}: {failure.error}</div>
      ))}
    </>
  );
}
