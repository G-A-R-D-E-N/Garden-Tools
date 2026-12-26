import { Fragment, useMemo, type CSSProperties, type ReactNode } from 'react';
import { FieldRows } from '../record/RecordForm';
import { LOCALIZED_VALUE, fieldOf, listOf, type Hints, type Snapshot } from '../record/recordModel';
import type { RecordEditor } from '../record/useRecordEditor';
import { parseBookText, type BookNode, type BookTag } from './bookMarkup';
import { HOLOTAPE_TARGETS, MESSAGE_BOX_BIT } from './textData';

const TAG_ELEMENT: Record<BookTag, 'p' | 'div' | 'strong' | 'em' | 'u' | 'span' | 'ul' | 'li'> = {
  p: 'p', div: 'div', b: 'strong', i: 'em', u: 'u', font: 'span', ul: 'ul', li: 'li',
};

const FONT_FAMILY = { handwritten: 'cursive', mono: 'monospace' } as const;

function renderNodes(nodes: BookNode[], key: string): ReactNode[] {
  return nodes.map((node, at) => {
    const id = `${key}.${at}`;
    if (node.kind === 'text') return <Fragment key={id}>{node.text}</Fragment>;
    if (node.kind === 'break') return <br key={id} />;
    if (node.kind === 'page') return <hr key={id} className="book-page-break" aria-label="Page break" />;
    if (node.kind === 'image') {
      return (
        <span key={id} className="book-image" title={node.src} style={{ width: node.width, height: node.height }}>
          Image: {node.src || '(no file)'}
        </span>
      );
    }
    const style: CSSProperties = {
      textAlign: node.align, color: node.color,
      fontSize: node.size === undefined ? undefined : `${node.size}px`,
      fontFamily: node.font === undefined ? undefined : FONT_FAMILY[node.font],
    };
    const Tag = TAG_ELEMENT[node.tag];
    return <Tag key={id} style={style}>{renderNodes(node.children, id)}</Tag>;
  });
}

function BookPreview({ text }: { text: string }) {
  const doc = useMemo(() => parseBookText(text), [text]);
  const pages: BookNode[][] = [[]];
  for (const node of doc.nodes) {
    if (node.kind === 'page') pages.push([]);
    else pages[pages.length - 1].push(node);
  }
  return (
    <div className="book-preview" role="group" aria-label="Book preview">
      {pages.map((page, at) => (
        <section key={at} className="book-page" aria-label={`Page ${at + 1}`}>{renderNodes(page, String(at))}</section>
      ))}
      {doc.unknownTags.length > 0 && (
        <p className="rec-warning">Tags the game does not draw: {doc.unknownTags.map(tag => `<${tag}>`).join(', ')}</p>
      )}
    </div>
  );
}

const shownText = (value: string | undefined) => (value === LOCALIZED_VALUE ? '(text kept in the string files)' : value ?? '');

function MessagePreview({ snap }: { snap: Snapshot }) {
  const title = shownText(fieldOf(snap, 'Full')?.value);
  const text = shownText(fieldOf(snap, 'Description')?.value);
  const box = (Number(fieldOf(snap, 'Flags')?.value) & MESSAGE_BOX_BIT) !== 0;
  if (!box) {
    const seconds = fieldOf(snap, 'DisplayTime')?.value || '0';
    return (
      <div className="msg-preview msg-note" role="group" aria-label="Notification preview">
        <div className="msg-text">{text}</div>
        <span className="rec-muted">Shown in the corner for {seconds} seconds.</span>
      </div>
    );
  }
  const buttons = listOf(snap, 'ButtonText').map(button => shownText(button.value));
  return (
    <div className="msg-preview msg-box" role="group" aria-label="Message box preview">
      {title && <div className="msg-title">{title}</div>}
      <div className="msg-text">{text}</div>
      <div className="msg-buttons">
        {(buttons.length > 0 ? buttons : ['OK']).map((button, at) => <span key={at} className="msg-button">{button}</span>)}
      </div>
      {buttons.length === 0 && <span className="rec-muted">No buttons set: the game shows one OK button.</span>}
    </div>
  );
}

export function MessageTextPanel({ editor, hints }: { editor: RecordEditor; hints: Hints }) {
  return (
    <>
      <FieldRows editor={editor} bases={['Description']} hints={hints} />
      <MessagePreview snap={editor.snap!} />
    </>
  );
}

export function BookTextPanel({ editor, hints }: { editor: RecordEditor; hints: Hints }) {
  const text = fieldOf(editor.snap!, 'BookText')?.value;
  return (
    <>
      <FieldRows editor={editor} bases={['BookText', 'TextOffsetX', 'TextOffsetY']} hints={hints} />
      {text === LOCALIZED_VALUE
        ? <p className="rec-muted">This plugin keeps book text in its string files, so there is nothing to preview here.</p>
        : <BookPreview text={text ?? ''} />}
    </>
  );
}

export function HolotapePanel({ editor, hints }: { editor: RecordEditor; hints: Hints }) {
  const snap = editor.snap!;
  const target = HOLOTAPE_TARGETS[fieldOf(snap, 'Type')?.value ?? ''];
  const present = target !== undefined && snap.fields.some(field => field.base === target.base);
  return (
    <>
      <FieldRows editor={editor} bases={['Type']} hints={hints} />
      {target === undefined && <p className="rec-muted">Choose a type to pick what the holotape plays.</p>}
      {target !== undefined && present && (
        <FieldRows editor={editor} bases={[target.base]} hints={{ [target.base]: { label: target.label, note: target.note } }} />
      )}
      {target !== undefined && !present && <p className="rec-muted">This holotape has no {target.label.toLowerCase()} row to edit.</p>}
    </>
  );
}
