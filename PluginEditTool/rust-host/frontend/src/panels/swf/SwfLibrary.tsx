import type { ReactNode } from 'react';
export interface SwfCharacterRow { id: number; kind: string; tagIndex: number; name: string; imported: string }
export interface SwfLabelRow { name: string; labelIndex: number; frame: number }
export interface SwfPlacementRow { tagIndex: number; depth: number; character: number | null; insideSprite: boolean }
export interface SwfLibraryProps {
  characters: SwfCharacterRow[];
  visibleCharacters: SwfCharacterRow[];
  characterFilter: string;
  setCharacterFilter: (v: string) => void;
  pickedCharacter: number | null;
  pickCharacter: (c: SwfCharacterRow) => Promise<void>;
  kindIcon: (kind: string) => ReactNode;
  labels: SwfLabelRow[];
  selectedLabel: (SwfLabelRow & { timeline: number }) | null;
  setSelectedLabel: (v: SwfLabelRow & { timeline: number }) => void;
  timeline: number;
  labelOwner: number;
  labelName: string;
  setLabelName: (v: string) => void;
  renameLabel: () => Promise<void>;
  removeLabel: () => Promise<void>;
  addLabel: () => Promise<void>;
  frame: number;
  placements: SwfPlacementRow[];
  placementTag: number | null;
  setPickedInstance: (v: number | null) => void;
  pickPlacement: (p: SwfPlacementRow) => Promise<void>;
}
export function SwfLibrary({
  characters, visibleCharacters, characterFilter, setCharacterFilter,
  pickedCharacter, pickCharacter, kindIcon, labels, selectedLabel, setSelectedLabel,
  timeline, labelOwner, labelName, setLabelName, renameLabel, removeLabel, addLabel,
  frame, placements, placementTag, setPickedInstance, pickPlacement,
}: SwfLibraryProps) {
  return (
        <aside className="swf-library" aria-label="Library">
          <section className="swf-section">
            <header><h4>Characters</h4><span className="swf-count">{characters.length}</span></header>
            {characters.length > 8 && (
              <input className="swf-filter" aria-label="Filter characters" placeholder="Filter by kind, id or name"
                value={characterFilter} onChange={event => setCharacterFilter(event.target.value)} />
            )}
            <ul className="swf-list">
              {visibleCharacters.map(character => (
                <li key={character.id}>
                  <button type="button" className="swf-item" aria-pressed={pickedCharacter === character.id} onClick={() => void pickCharacter(character)}>
                    {kindIcon(character.kind)}
                    <span>{character.kind} #{character.id}</span>
                    {(character.name || character.imported) && <span className="swf-item-note">{character.name || character.imported}</span>}
                  </button>
                </li>
              ))}
            </ul>
          </section>
          <section className="swf-section">
            <header><h4>Frame labels</h4><span className="swf-count">{labels.length}</span></header>
            {labels.length === 0 && <p className="swf-hint">No labels on this timeline yet.</p>}
            <ul className="swf-list">
              {labels.map(label => (
                <li key={label.labelIndex}>
                  <button type="button" className="swf-item" aria-pressed={selectedLabel?.labelIndex === label.labelIndex}
                    onClick={() => { setSelectedLabel({ ...label, timeline }); setLabelName(label.name); }}>
                    <span>{labelOwner === 0 ? 'root' : `sprite ${labelOwner}`} · {label.name}</span>
                    <span className="swf-item-note">frame {label.frame}</span>
                  </button>
                </li>
              ))}
            </ul>
            <div className="swf-label-edit">
              <input aria-label="Label name" placeholder="Label name" value={labelName} onChange={event => setLabelName(event.target.value)} />
              <div className="swf-row">
                <button type="button" className="button" onClick={() => void renameLabel()} disabled={!selectedLabel}>Rename</button>
                <button type="button" className="button" onClick={() => void removeLabel()} disabled={!selectedLabel}>Remove</button>
                <button type="button" className="button" onClick={() => void addLabel()} disabled={!labelName.trim()}>Add at frame {frame}</button>
              </div>
            </div>
          </section>
          <section className="swf-section">
            <header><h4>Placements</h4><span className="swf-count">{placements.length}</span></header>
            <ul className="swf-list">
              {placements.map(item => (
                <li key={item.tagIndex}>
                  <button type="button" className="swf-item" aria-pressed={placementTag === item.tagIndex} onClick={() => { setPickedInstance(null); void pickPlacement(item); }}>
                    <span>{item.insideSprite ? `sprite @${item.tagIndex}` : `depth ${item.depth}`} · {item.character ?? 0}</span>
                    <span className="swf-item-note">{item.insideSprite ? 'inside a sprite' : 'main timeline'}</span>
                  </button>
                </li>
              ))}
            </ul>
          </section>
        </aside>
  );
}
