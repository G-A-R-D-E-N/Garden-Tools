import type { CellListItem } from '../../core/backend';
import { formatLocation, primaryLabel, scrollIntoNearest } from './cellBrowserModel';

interface CellBrowserRowProps {
  item: CellListItem;
  nested: boolean;
  highlighted?: boolean;
  activeCellFormKey: string | null;
  hasCatalog: boolean;
  onPickItem: (item: CellListItem) => void;
  onCellMenu?: (item: CellListItem | null, x: number, y: number) => void;
}

export default function CellBrowserRow({
  item, nested, highlighted = false, activeCellFormKey, hasCatalog, onPickItem, onCellMenu,
}: CellBrowserRowProps) {
  const active = activeCellFormKey === item.formKey;
  const primary = primaryLabel(item);
  return (
    <div
      className={`cell-suggest-row cell-catalog-row${nested ? ' cell-tree-leaf' : ''}${active ? ' selected' : ''}${highlighted ? ' highlighted' : ''}`}
      ref={highlighted ? scrollIntoNearest : undefined}
      onClick={() => onPickItem(item)}
      onContextMenu={onCellMenu ? e => {
        e.preventDefault();
        e.stopPropagation();
        onCellMenu?.(item, e.clientX, e.clientY);
      } : undefined}
      title={`${primary}${item.name ? ` — ${item.name}` : ''} [${item.formKey}]`}
    >
      <div className="cell-catalog-row-main">
        <span className="cell-suggest-id">{primary}</span>
        {item.name && <span className="cell-suggest-name">"{item.name}"</span>}
        <span className="cell-suggest-plugin">{item.plugin}</span>
      </div>
      {hasCatalog && (
        <div className="cell-catalog-row-meta">
          <span className={`cell-kind-tag ${item.interior ? 'interior' : 'exterior'}`}>
            {formatLocation(item)}
          </span>
          <span className="cell-formkey-tag">{item.formKey}</span>
        </div>
      )}
    </div>
  );
}
