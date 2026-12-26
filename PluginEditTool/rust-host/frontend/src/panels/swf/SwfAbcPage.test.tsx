import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import SwfAbcPage, { type AbcReply } from './SwfAbcPage';

afterEach(cleanup);

it('caps the method buttons across blocks and shows the rest on request', () => {
  const methods = Array.from({ length: 300 }, (_, index) => ({ index, name: `m${index}`, returnType: 'void', hasBody: true }));
  const blocks = [0, 1].map(abc => ({ abc, name: `b${abc}`, classes: [], scripts: [], methods }));
  const onApplied = vi.fn<(reply: AbcReply) => Promise<void>>();
  const { container } = render(<SwfAbcPage blocks={blocks} error="" revision={0} onApplied={onApplied} />);
  expect(container.querySelectorAll('.swf-item').length).toBe(500);
  fireEvent.click(screen.getByText('Show more (100 more methods)'));
  expect(container.querySelectorAll('.swf-item').length).toBe(600);
  expect(screen.queryByText(/Show more/)).toBeNull();
});
