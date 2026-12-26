import { cleanup, render, screen } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import BrokenRefsModal from './BrokenRefsModal';

afterEach(cleanup);

// Regression: a truncated scan looked complete because the limit and truncation were buried in raw JSON.
it('says when the scan was truncated and lists one finding per line', () => {
  const report = JSON.stringify({ findings: ['Missing ref A', 'Missing ref B'], returned: 2, limit: 2, truncated: true });
  const { container } = render(<BrokenRefsModal report={report} onClose={() => {}} />);

  expect(screen.getByRole('alert').textContent)
    .toBe('2 findings (scan limit 2). The list is truncated: more problems were not reported.');
  expect(container.querySelector('pre')?.textContent).toBe('Missing ref A\nMissing ref B');
});

it('shows a report that is not a scan result unchanged', () => {
  const { container } = render(<BrokenRefsModal report="old report" onClose={() => {}} />);

  expect(container.querySelector('pre')?.textContent).toBe('old report');
  expect(screen.queryByRole('alert')).toBeNull();
});
