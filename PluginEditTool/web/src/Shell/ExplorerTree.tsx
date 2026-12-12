import { useEffect, useRef, useState, type KeyboardEvent } from 'react';
import { ChevronRight, ChevronDown, Database, FileBox } from 'lucide-react';
import type { AppInterop } from '../core/backend';
import { errorText } from '../core/errors';
import { useActiveFile } from '../core/activeFile';
import { RECORD_DRAG_MIME, endRecordDrag, startRecordDrag } from '../panels/record/recordDragDrop';

export interface RecordNode {
  Key: string;
  ConflictStatus: number;
  IsRecordNode: boolean;
  HasChildren: boolean;
  FilePath: string;
}

function treeScope(row: HTMLElement): ParentNode {
  let top = row.closest('.tree-node');
  for (let up = top?.parentElement?.closest('.tree-node'); up; up = up.parentElement?.closest('.tree-node')) top = up;
  return top?.parentElement ?? document;
}

function moveTreeFocus(row: HTMLElement, step: 1 | -1) {
  const rows = [...treeScope(row).querySelectorAll<HTMLElement>('.tree-row[tabindex]')];
  rows[rows.indexOf(row) + step]?.focus();
}

export default function ExplorerTree({ path, node, backend, onOpenRecord, onOpenFileHeader, onPluginContextMenu, onDeleteRecord, tabStop }: {
  path: string;
  node: RecordNode;
  backend: AppInterop | null;
  onOpenRecord: (path: string, node: RecordNode) => void;
  onOpenFileHeader?: (pluginName: string) => void;
  onPluginContextMenu?: (plugin: string, x: number, y: number) => void;
  onDeleteRecord?: (path: string, node: RecordNode) => void;
  tabStop?: boolean;
}) {
  const activeFile = useActiveFile();
  const [expanded, setExpanded] = useState(false);
  const [children, setChildren] = useState<RecordNode[]>([]);
  const [loading, setLoading] = useState(false);
  const [loadError, setLoadError] = useState('');
  const [seenNode, setSeenNode] = useState(node);
  const requests = useRef(0);

  if (seenNode !== node) {
    setSeenNode(node);
    if (!expanded) setChildren([]);
    else if (node.HasChildren) {
      setLoading(true);
      setLoadError('');
    }
  }

  useEffect(() => {
    if (!expanded || !node.HasChildren) return;
    const mine = ++requests.current;
    const current = () => mine === requests.current;
    (backend ? backend.GetChildren(path) : Promise.reject(new Error('Host bridge is not available')))
      .then(json => {
        if (!current()) return;
        setChildren(JSON.parse(json));
        setLoadError('');
      })
      .catch(err => { if (current()) { setChildren([]); setLoadError(errorText(err)); } })
      .finally(() => { if (current()) setLoading(false); });
  }, [node, expanded, backend, path]);

  const shown = node.HasChildren ? children : [];
  const pluginRow = !node.IsRecordNode && !path.includes('\\') && onPluginContextMenu;

  const toggle = () => {
    if (!expanded && node.HasChildren) {
      setLoading(true);
      setLoadError('');
    } else if (expanded) {
      requests.current++;
      setLoading(false);
    }
    setExpanded(!expanded);
  };

  const activate = () => { if (node.IsRecordNode) onOpenRecord(path, node); else toggle(); };
  const onRowKey = (e: KeyboardEvent<HTMLDivElement>) => {
    if (e.target !== e.currentTarget || e.altKey || e.ctrlKey || e.metaKey) return;
    const handled = () => { e.preventDefault(); e.stopPropagation(); };
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') { handled(); moveTreeFocus(e.currentTarget, e.key === 'ArrowDown' ? 1 : -1); }
    else if (e.key === 'Enter' || e.key === ' ') { handled(); activate(); }
    else if (e.key === 'ArrowRight' && node.HasChildren && !expanded) { handled(); toggle(); }
    else if (e.key === 'ArrowLeft' && expanded) { handled(); toggle(); }
    else if (e.key === 'Delete' && node.IsRecordNode && onDeleteRecord) { handled(); onDeleteRecord(path, node); }
  };

  return (
    <div className="tree-node">
      <div
        className={`tree-row ${node.IsRecordNode ? 'is-record' : ''}`}
        onClick={activate}
        tabIndex={(tabStop ?? !path.includes('\\')) ? 0 : -1}
        onKeyDown={onRowKey}
        draggable={node.IsRecordNode || undefined}
        onDragStart={node.IsRecordNode ? e => {
          startRecordDrag({ path, key: node.Key });
          e.dataTransfer?.setData(RECORD_DRAG_MIME, JSON.stringify({ path, key: node.Key }));
          e.dataTransfer?.setData('text/plain', node.Key);
          if (e.dataTransfer) e.dataTransfer.effectAllowed = 'link';
        } : undefined}
        onDragEnd={node.IsRecordNode ? endRecordDrag : undefined}
        onContextMenu={pluginRow ? e => { e.preventDefault(); onPluginContextMenu(path, e.clientX, e.clientY); } : undefined}
      >
        <div className="tree-icon-container">
          {node.HasChildren ? (
            expanded ? <ChevronDown size={14} /> : <ChevronRight size={14} />
          ) : <div style={{width: 14}}/>}
        </div>
        <div className="tree-icon">
          {node.IsRecordNode ? <FileBox size={14} color="#569CD6"/> : <Database size={14} color="#DCDCAA" />}
        </div>
        <span
          className="tree-label"
          style={node.ConflictStatus === 1 ? { color: '#c79a5e' }
            : node.ConflictStatus === 2 ? { color: '#b07a7a' }
            : undefined}
        >{node.Key}</span>
        {pluginRow && activeFile !== null && node.Key.toLowerCase() === activeFile.toLowerCase() && <span className="tree-loading" title="Active file">active</span>}
        {node.HasChildren && loading && <span className="tree-loading">...</span>}
        {node.HasChildren && !loading && loadError && (
          <span className="tree-loading" style={{ color: '#f44747' }} title={loadError}>failed</span>
        )}
      </div>
      {expanded && (
        <div className="tree-children">
          {!path.includes('\\') && !node.IsRecordNode && onOpenFileHeader && (
            <div className="tree-node">
              <div
                className="tree-row is-record"
                onClick={() => onOpenFileHeader(node.Key)}
                title={`View ${node.Key} File Header (Masters & ESL)`}
              >
                <div className="tree-icon-container"><div style={{ width: 14 }} /></div>
                <div className="tree-icon"><FileBox size={14} color="#4ec9b0" /></div>
                <span className="tree-label">File Header</span>
              </div>
            </div>
          )}
          {shown.map((c, i) => (
            <ExplorerTree key={`${c.Key}:${i}`} path={`${path}\\${c.Key}`} node={c} backend={backend} onOpenRecord={onOpenRecord} onDeleteRecord={onDeleteRecord} tabStop={false} />
          ))}
        </div>
      )}
    </div>
  );
}
