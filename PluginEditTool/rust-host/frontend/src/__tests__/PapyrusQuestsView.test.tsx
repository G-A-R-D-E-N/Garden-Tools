import { describe, expect, it } from 'vitest';
import {
  applyByteEdits, byteOffset, editorIndex, samePath, utf8ToUtf16Index,
} from '../panels/papyrus/papyrusOffsets';

describe('papyrus byte offsets and rename edits', () => {
  it('maps editor characters to UTF-8 byte offsets and back for non-ASCII text', () => {
    const text = 'caf\u00e9 \u2603 script';
    const caret = text.indexOf(' script');
    const offset = byteOffset(text, caret);
    expect(offset).toBe(9);
    expect(utf8ToUtf16Index(text, offset)).toBe(caret);
    expect(utf8ToUtf16Index(text, 0)).toBe(0);
  });

  it('converts CRLF offsets and applies duplicate rename spans from the end', () => {
    const text = 'line one\r\nline two';
    expect(editorIndex(text, byteOffset(text, text.indexOf('two')))).toBe(text.indexOf('two') - 1);
    const edited = applyByteEdits(text, [
      { start: 0, length: 4, newText: 'LINE' },
      { start: 0, length: 4, newText: 'IGNORED' },
      { start: 15, length: 3, newText: '2' },
    ]);
    expect(edited).toBe('LINE one\r\nline 2');
    expect(samePath('Scripts/Quest.psc', 'scripts\\quest.PSC')).toBe(true);
    expect(samePath('Scripts/Quest.psc', 'Scripts/Other.psc')).toBe(false);
  });
});
