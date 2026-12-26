import type { RefObject, UIEvent as ReactUIEvent } from 'react';
import type { PapyrusEditorApi } from './usePapyrusEditor';

interface Props {
  buffer: string;
  errorLines: Set<number>;
  editor: PapyrusEditorApi;
  editorRef: RefObject<HTMLTextAreaElement | null>;
  gutterRef: RefObject<HTMLDivElement | null>;
}

export function PapyrusCodeEditor({ buffer, errorLines, editor, editorRef, gutterRef }: Props) {
  const { completion, acceptCompletion, closeCompletion, onEditorInput, onEditorKeyDown, onEditorClick } = editor;
  const lineCount = Math.max(1, buffer.split('\n').length);
  return (
    <div className="papyrus-editor-wrap">
      <div className="papyrus-gutter" ref={gutterRef}>
        {Array.from({ length: lineCount }, (_, i) => (
          <div key={i} className={errorLines.has(i + 1) ? 'err' : undefined}>{i + 1}</div>
        ))}
      </div>
      <textarea
        ref={editorRef}
        className="papyrus-editor"
        spellCheck={false}
        value={buffer}
        placeholder={'Open a .psc, or drag one in, or just start typing.\n\nSyntax errors, the outline and go-to-definition update as you type.\nCtrl+click or F12 follows a symbol; Ctrl+S saves.'}
        onChange={e => onEditorInput(e.target)}
        onBlur={closeCompletion}
        onKeyDown={onEditorKeyDown}
        onClick={onEditorClick}
        onScroll={(e: ReactUIEvent<HTMLTextAreaElement>) => {
          const gutter = gutterRef.current;
          if (gutter) gutter.scrollTop = e.currentTarget.scrollTop;
        }}
      />
      {completion && (
        <div className="papyrus-complete" role="listbox">
          {completion.items.map((item, i) => (
            <button key={i} role="option" aria-selected={i === completion.active}
                    className={`papyrus-complete-row ${i === completion.active ? 'active' : ''}`}
                    onMouseDown={e => { e.preventDefault(); acceptCompletion(item); }}>
              <span className="papyrus-complete-label">{item.label}</span>
              <span className="papyrus-complete-kind">{item.kind}</span>
              <span className="papyrus-complete-detail">{item.detail}</span>
            </button>
          ))}
        </div>
      )}
    </div>
  );
}
