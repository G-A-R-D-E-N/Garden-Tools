import { ChevronDown, ChevronRight, Dices, Undo2 } from 'lucide-react';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import { SliderRow } from './SliderStudioParts';
import { SIZE_LABEL } from './sliderStudioModel';
import { parseGroupList, weightsFor } from './sliderStudioModel';
import { toggleIn } from './useStudioBase';
import type { Studio } from './useStudio';

function PresetSaveButtons({ studio }: { studio: Studio }) {
  const { busy } = studio.status;
  const { listing } = studio.body;
  const { presetName, activePresetPath, presetIsArchived, currentPreset } = studio.library;
  const { writePreset, setSaveAs, setNewPresetName, setNewPresetGroups } = studio.presets;
  const hasSliders = listing.sliders.length > 0;
  return (
    <>
      <button className="sidebar-action-btn" disabled={busy || !hasSliders || presetName === '' || activePresetPath === ''}
              onClick={() => void writePreset(presetName, null, true)}
              title={presetIsArchived
                ? `Choose a file to save ${presetName} (archived presets are read-only)`
                : currentPreset ? `Overwrite ${presetName}, keeping its groups` : 'Choose a preset first'}>Save</button>
      <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => {
        setSaveAs(open => !open);
        setNewPresetName(presetName);
        setNewPresetGroups(currentPreset?.groups.join(', ') ?? '');
      }}>Save as</button>
    </>
  );
}

function PresetBar({ studio }: { studio: Studio }) {
  const { nif } = studio;
  const { busy, setError, guard } = studio.status;
  const { settings, updateSettings } = studio.prefs;
  const { bodyPath } = studio.body;
  const {
    presets, presetName, presetQuery, setPresetQuery, presetGroup, setPresetGroup, shownPresets, knownGroups,
    activePresetPath, readPresets, choosePresets,
  } = studio.library;
  const { applyPreset, randomPreset } = studio.presets;
  return (
    <div className="slider-studio-bar" aria-label="Presets">
      <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void choosePresets()}
              title={activePresetPath || 'Choose a BodySlide SliderPresets .xml file'}>Preset file</button>
      <DataFilePicker
        extensions={['.xml']}
        kind="BodySlide preset"
        label="Presets from Data…"
        disabled={!nif || busy}
        onError={setError}
        onOpen={file => void guard(async () => { if (nif) await readPresets(nif, file.diskPath, file.archived); })}
      />
      <input className="nif-in slider-studio-search" value={presetQuery} placeholder="Find preset" aria-label="Find preset"
             onChange={e => setPresetQuery(e.target.value)} disabled={presets.length === 0} />
      {knownGroups.length > 0 ? (
        <select className="nif-in" value={presetGroup} aria-label="Preset group" onChange={e => setPresetGroup(e.target.value)}>
          <option value="">All groups</option>
          {knownGroups.map(g => <option key={g} value={g}>{g}</option>)}
        </select>
      ) : null}
      <select className="nif-in slider-studio-presets" value={presetName} aria-label="Preset"
              disabled={busy || presets.length === 0 || bodyPath === ''} onChange={e => void applyPreset(e.target.value)}>
        <option value="">{presets.length === 0 ? 'no presets' : `${shownPresets.length} of ${presets.length} presets`}</option>
        {presetName !== '' && !shownPresets.some(p => p.name === presetName) ? <option value={presetName}>{presetName}</option> : null}
        {shownPresets.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
      </select>
      <button className="sidebar-action-btn" disabled={busy || bodyPath === '' || shownPresets.length < 2}
              onClick={randomPreset} aria-label="Random preset" title="Load a random preset from the list shown">
        <Dices size={13} />
      </button>
      <label className="nif-flabel" title="Hide presets meant for outfits, like refit, bikini or armor presets">
        <input type="checkbox" checked={settings.hideOutfitPresets}
               onChange={e => updateSettings({ hideOutfitPresets: e.target.checked })} /> hide outfit presets
      </label>
      <PresetSaveButtons studio={studio} />
    </div>
  );
}

function SaveAsBar({ studio }: { studio: Studio }) {
  const { busy } = studio.status;
  const { settings } = studio.prefs;
  const { presetIsArchived } = studio.library;
  const {
    saveAs, newPresetName, setNewPresetName, newPresetGroups, setNewPresetGroups, replacePreset, setReplacePreset,
    writePreset,
  } = studio.presets;
  if (!saveAs) return null;
  return (
    <div className="slider-studio-bar" aria-label="Save preset as">
      <input className="nif-in" value={newPresetName} placeholder="Preset name" aria-label="New preset name"
             onChange={e => setNewPresetName(e.target.value)} />
      <input className="nif-in" value={newPresetGroups} placeholder="Groups, comma separated" aria-label="Preset groups"
             onChange={e => setNewPresetGroups(e.target.value)} />
      <label className="nif-flabel">
        <input type="checkbox" checked={replacePreset} onChange={e => setReplacePreset(e.target.checked)} /> replace
      </label>
      <button className="sidebar-action-btn" disabled={busy || newPresetName.trim() === ''}
              onClick={() => void writePreset(newPresetName.trim(), parseGroupList(newPresetGroups), replacePreset)}>
        Save preset
      </button>
      <span className="nif-flabel">{!presetIsArchived && settings.presetPath ? settings.presetPath : 'you will pick the file'}</span>
    </div>
  );
}

function SliderToolsBar({ studio }: { studio: Studio }) {
  const { busy } = studio.status;
  const { dual, previewSize } = studio.prefs;
  const { listing, history } = studio.body;
  const { copySize, undo, resetAll, switchDual, choosePreviewSize } = studio.edits;
  const { query, setQuery, showHidden, setShowHidden, changedOnly, setChangedOnly, hiddenCount, changedCount } = studio.filters;
  const hasSliders = listing.sliders.length > 0;
  return (
    <div className="slider-studio-bar" aria-label="Slider tools">
      <input className="nif-in slider-studio-search" value={query} placeholder="Filter sliders" aria-label="Filter sliders"
             onChange={e => setQuery(e.target.value)} />
      <label className="nif-flabel">
        <input type="checkbox" checked={changedOnly} onChange={e => setChangedOnly(e.target.checked)} /> changed ({changedCount})
      </label>
      {hiddenCount > 0 ? (
        <label className="nif-flabel">
          <input type="checkbox" checked={showHidden} onChange={e => setShowHidden(e.target.checked)} /> hidden ({hiddenCount})
        </label>
      ) : null}
      <label className="nif-flabel" title="Edit the Low and High body sizes apart, like BodySlide; off keeps both the same">
        <input type="checkbox" checked={dual} onChange={e => switchDual(e.target.checked)} /> Low and High
      </label>
      {dual ? (
        <>
          <select className="nif-in" value={previewSize} aria-label="Preview size"
                  onChange={e => choosePreviewSize(e.target.value === 'small' ? 'small' : 'big')}>
            <option value="big">Show High</option>
            <option value="small">Show Low</option>
          </select>
          <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => copySize('small')}>Low to High</button>
          <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => copySize('big')}>High to Low</button>
        </>
      ) : null}
      <span className="slider-studio-spacer" />
      <button className="sidebar-action-btn" disabled={busy || history.length === 0} onClick={undo} title="Undo the last slider change">
        <Undo2 size={13} /> Undo
      </button>
      <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => resetAll(false)}>Defaults</button>
      <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => resetAll(true)}>Zero all</button>
    </div>
  );
}

function SliderList({ studio }: { studio: Studio }) {
  const { busy } = studio.status;
  const { sizes } = studio.prefs;
  const { listing, values } = studio.body;
  const { moveSlider, resetSlider } = studio.edits;
  const { collapsed, setCollapsed } = studio.library;
  const { query, groups } = studio.filters;
  const hasSliders = listing.sliders.length > 0;
  return (
    <div className="slider-studio-list">
      {!hasSliders ? (
        <span className="nif-flabel">Choose a body NIF and its .osp (or .tri) to get sliders.</span>
      ) : groups.length === 0 ? (
        <span className="nif-flabel">No slider matches the filter.</span>
      ) : groups.map(group => {
        const closed = collapsed.has(group.name) && query === '';
        return (
          <div key={group.name} className="slider-studio-group">
            <button className="slider-studio-group-head" aria-expanded={!closed}
                    onClick={() => setCollapsed(c => toggleIn(c, group.name))}>
              {closed ? <ChevronRight size={13} /> : <ChevronDown size={13} />}
              {group.name}
              <span className="slider-studio-count">{group.sliders.length}</span>
            </button>
            {closed ? null : (
              <ul className="slider-studio-sliders">
                {group.sliders.map(({ slider, display }) => (
                  <SliderRow key={`${slider.source}:${slider.name}`} slider={slider} display={display} values={values}
                             sizes={sizes} disabled={busy} onMove={moveSlider} onReset={resetSlider} />
                ))}
              </ul>
            )}
          </div>
        );
      })}
    </div>
  );
}

export default function StudioSlidersTab({ studio }: { studio: Studio }) {
  const { nif } = studio;
  const { busy } = studio.status;
  const { settings, dual, shownSize } = studio.prefs;
  const { bodyPath, listing, values, saveBody } = studio.body;
  const { chooseCategories } = studio.library;
  const slid = weightsFor(listing.sliders, values, shownSize).length > 0;
  return (
    <section className="slider-studio-pane" aria-label="Sliders">
      <PresetBar studio={studio} />
      <SaveAsBar studio={studio} />
      <SliderToolsBar studio={studio} />
      <SliderList studio={studio} />
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseCategories()}
                title="BodySlide's SliderCategories folder groups and names the sliders">Slider categories</button>
        <span className="nif-flabel">{settings.categoryPath || 'no categories: sliders show in one list'}</span>
        <span className="slider-studio-spacer" />
        <button className="sidebar-action-btn" disabled={busy || bodyPath === '' || !slid} onClick={() => void saveBody()}>
          {dual ? `Save slid body (${SIZE_LABEL[shownSize]}) as new NIF` : 'Save slid body as new NIF'}
        </button>
      </div>
    </section>
  );
}
