import { useEffect, useEffectEvent, useState } from 'react';
import { errorText } from '../../../core/errors';
import RegionEntries from './RegionEntries';
import RegionMap from './RegionMap';
import { areaProblem, colorCss, colorHex, emptyExtent, growExtent, parseColorHex, squareAround, type Point } from './regionGeometry';
import { parseRegionList, type Region, type RegionArea, type RegionEntry, type RegionList } from './regionModel';
import './RegionEditor.css';

type Changes = Record<string, unknown>;

export default function RegionEditor({ worldspace, reloadKey = 0, load, onSet, onCreate }: {
  worldspace: string;
  reloadKey?: number;
  load: () => Promise<string>;
  onSet: (regionKey: string, changes: Changes) => Promise<string | null>;
  onCreate: (editorId: string) => Promise<string | null>;
}) {
  const [list, setList] = useState<RegionList | null>(null);
  const [revision, setRevision] = useState(0);
  const [loaded, setLoaded] = useState(0);
  const [selectedKey, setSelectedKey] = useState<string | null>(null);
  const [draft, setDraft] = useState<{ key: string; areas: RegionArea[] } | null>(null);
  const [message, setMessage] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [newName, setNewName] = useState('');

  const fetchRegions = useEffectEvent(() => load());
  useEffect(() => {
    let live = true;
    Promise.resolve().then(() => fetchRegions()).then(raw => {
      if (!live) return;
      setList(parseRegionList(raw));
      setLoaded(n => n + 1);
      setDraft(null);
    }).catch(err => {
      if (!live) return;
      setMessage(errorText(err));
      setDraft(null);
    });
    return () => { live = false; };
  }, [worldspace, revision, reloadKey]);

  const regions = list?.regions ?? [];
  const selected: Region | null = regions.find(region => region.formKey === selectedKey) ?? null;
  const areas = draft && draft.key === selected?.formKey ? draft.areas : selected?.areas ?? [];

  const run = async (act: () => Promise<string | null>) => {
    setBusy(true);
    try {
      const failure = await act();
      setMessage(failure);
      return failure === null;
    } catch (err) {
      setMessage(errorText(err));
      return false;
    } finally {
      setBusy(false);
    }
  };

  const save = async (changes: Changes) => {
    if (!selected) return false;
    const ok = await run(() => onSet(selected.formKey, changes));
    if (ok) setRevision(r => r + 1);
    else setDraft(null);
    return ok;
  };

  const commitAreas = (next: RegionArea[]) => {
    const problem = next.map(area => areaProblem(area.points)).find(Boolean);
    if (problem) {
      setDraft(null);
      setMessage(problem);
      return Promise.resolve(false);
    }
    return save({ areas: next });
  };

  const withPoints = (index: number, points: Point[]) => areas.map((area, i) => (i === index ? { ...area, points } : area));

  const addArea = () => {
    let extent = emptyExtent();
    for (const area of areas) extent = growExtent(extent, area.points);
    const center: Point = Number.isFinite(extent.minX) ? [(extent.minX + extent.maxX) / 2, (extent.minY + extent.maxY) / 2] : [0, 0];
    void commitAreas([...areas, { edgeFalloff: 0, points: squareAround([Math.round(center[0]), Math.round(center[1])]), anam: null }]);
  };

  const create = async () => {
    const name = newName.trim();
    if (!name) {
      setMessage('Give the new region an editor ID.');
      return;
    }
    if (await run(() => onCreate(name))) {
      setNewName('');
      setSelectedKey(null);
      setRevision(r => r + 1);
    }
  };

  return (
    <div className="cell-edit cell-edit-stacked region-editor">
      <div className="cell-layers-head"><span>Regions</span></div>
      <div className="region-row">
        <input aria-label="New region editor ID" placeholder="New region editor ID" value={newName} onChange={e => setNewName(e.target.value)} />
        <button type="button" disabled={busy} onClick={() => void create()}>New region</button>
      </div>
      {list && regions.length === 0 && <div className="region-note">This worldspace has no regions yet.</div>}
      {list && list.unreadable.length > 0 && (
        <div className="papyrus-warn">{`${list.unreadable.length} region(s) could not be read: ${list.unreadable.map(u => u.formKey).join(', ')}`}</div>
      )}
      {regions.length > 0 && (
        <>
          <div className="region-list" role="listbox" aria-label="Regions">
            {regions.map(region => (
              <button
                type="button"
                key={region.formKey}
                role="option"
                aria-selected={region.formKey === selectedKey}
                className={`region-item${region.formKey === selectedKey ? ' active' : ''}`}
                onClick={() => { setSelectedKey(region.formKey); setDraft(null); }}
              >
                <span className="region-swatch" style={{ background: colorCss(region.mapColor) }} />
                {region.editorId || region.formKey}
                <small>{` ${region.areas.length} area(s)`}</small>
              </button>
            ))}
          </div>
          <RegionMap
            regions={regions}
            selectedKey={selectedKey}
            areas={areas}
            onSelect={key => { setSelectedKey(key); setDraft(null); }}
            onPreview={(index, points) => selected && setDraft({ key: selected.formKey, areas: withPoints(index, points) })}
            onCommit={(index, points) => void commitAreas(withPoints(index, points))}
          />
          <div className="region-note">Drag a point to move it, drag an edge to add one, right-click a point to delete it.</div>
        </>
      )}
      {selected && (
        <div className="region-detail" key={`${selected.formKey}:${loaded}`}>
          <div className="region-row">
            <label className="cell-edit-field"><span>Map colour</span>
              <input
                type="color"
                defaultValue={colorHex(selected.mapColor)}
                onBlur={e => {
                  const color = parseColorHex(e.currentTarget.value);
                  if (color && colorHex(color) !== colorHex(selected.mapColor)) void save({ mapColor: color });
                }}
              />
            </label>
            <button type="button" disabled={busy} onClick={addArea}>Add area</button>
          </div>
          {areas.map((area, index) => (
            <div key={index} className="region-row">
              <span>{`Area ${index + 1}: ${area.points.length} points`}</span>
              <label className="cell-edit-field"><span>Edge fall-off</span>
                <input
                  type="number"
                  min={0}
                  step={1}
                  defaultValue={area.edgeFalloff}
                  onBlur={e => {
                    const value = Math.round(Number(e.currentTarget.value));
                    if (Number.isFinite(value) && value >= 0 && value !== area.edgeFalloff) {
                      void commitAreas(areas.map((a, i) => (i === index ? { ...a, edgeFalloff: value } : a)));
                    }
                  }}
                />
              </label>
              <button type="button" disabled={busy} onClick={() => void commitAreas(areas.filter((_, i) => i !== index))}>Remove area</button>
            </div>
          ))}
          <RegionEntries
            entries={selected.entries}
            onSave={async (entries: RegionEntry[]) => ((await save({ entries })) ? null : 'The entries were not saved.')}
          />
        </div>
      )}
      {message && <div className="papyrus-warn">{message}</div>}
    </div>
  );
}
