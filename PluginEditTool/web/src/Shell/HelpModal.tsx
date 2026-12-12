import { useEffect } from 'react';
import { Compass, GraduationCap, X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { HELP_SHORTCUTS } from './helpShortcuts';
import { CELL_VIEW_HOTKEYS } from '../util/cellViewKeys';

export const LOG_PATH_WINDOWS = '%APPDATA%\\FO4RecordEditor\\logs\\FO4IDE.log';
export const LOG_PATH_LINUX = '$XDG_CONFIG_HOME/FO4RecordEditor/logs/FO4IDE.log (default ~/.config/FO4RecordEditor/logs/FO4IDE.log)';
export const BUG_REPORT_URL = 'https://github.com/G-A-R-D-E-N/Garden-Tools/issues';

export default function HelpModal({ onClose, onStartTour, onOpenTutorial }: { onClose: () => void; onStartTour?: () => void; onOpenTutorial?: () => void }) {
  const { t } = useTranslation();
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);
  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel" style={{ maxWidth: 620 }} onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title">Help</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        <div style={{ padding: '14px 18px', fontSize: 13, lineHeight: 1.65 }}>
          <p><strong>Loading your game or modlist.</strong> Click <em>Load Game / Mods</em> and pick
            either your Mod Organizer 2 instance folder (the one holding <code>mods/</code> and{' '}
            <code>profiles/</code>) or your Fallout 4 game / <code>Data</code> folder.</p>
          <p><strong>Edits are in memory until saved.</strong> Changing a field marks the plugin dirty;
            use Save on that plugin (or the Spreadsheet&apos;s Save Changes) to write it to disk.</p>
          <p><strong>Apply Script</strong> (Records &amp; Data) runs a Lua or JavaScript script over the records of
            the plugins you pick; the Lua tab has the API reference. It starts in Dry run, so writes are only logged. Stop ends it at once; real
            writes go through the normal field edit path and stay in memory until you save the plugin.</p>
          <p><strong>Patch Rules</strong> (Records &amp; Data) saves rules of a filter plus actions (multiply or set a
            number, add or remove a keyword, add a leveled list entry, rename). Preview lists record, field, old and new
            value first; Apply stages overrides of the winning records in a patch plugin that you then save.</p>
          <p><strong>Apply Script API.</strong> <code>api.records()</code>, <code>api.record(formKey)</code>,{' '}
            <code>api.find(editorId)</code>, <code>api.search()</code>, <code>api.referencedBy()</code>,{' '}
            <code>api.masters(plugin)</code> and <code>api.eslEligibility(plugin)</code> read. A record handle has{' '}
            <code>getPath</code>, <code>getNumber</code>, <code>getInt</code>, <code>versions</code>,{' '}
            <code>master</code>, <code>winning</code> and <code>overrides</code>, and writes with{' '}
            <code>setPath</code>, <code>setEditorId</code>, <code>setName</code>, <code>setFlags</code>,{' '}
            <code>addListItem</code>, <code>removeListItem</code>, <code>addFormListEntry</code>,{' '}
            <code>removeFormListEntry</code>, <code>copyAsOverride</code>, <code>copyAsNew</code> and{' '}
            <code>delete</code>. <code>api.createRecord</code>, <code>api.addMasters</code>,{' '}
            <code>api.cleanUnusedMasters</code> and <code>api.createPlugin</code> change plugins, and{' '}
            <code>api.exportText</code> / <code>api.exportCsv</code> offer a file to save.</p>
          <p><strong>Active file.</strong> The chip at the top right is the plugin your edits go to by
            default. Every Save into / Copy as override dialog opens on it, and warns when the target you
            pick would create a new plugin. Pick it from the chip; the dialogs still let you choose another.</p>
          <p><strong>Command line.</strong> <code>--vqsc</code> or <code>--conflicts</code> opens the window on
            the conflicts view. <code>--filter &lt;spec&gt;</code> opens it with the record filter applied, for
            example <code>--filter &quot;signature=NPC_,WEAP;preset=conflicts&quot;</code> (keys: signature, text,
            plugin, category, role, deleted, itm, preset), and <code>--list-records --filter &lt;spec&gt;</code>{' '}
            prints the matching records and exits. <code>--generate-previs</code>, <code>--build-cdx</code> and{' '}
            <code>--compile-papyrus</code> run the Creation Kit equivalents with no window; see <code>--help</code>.</p>
          <p><strong>Cell Tools tab.</strong> In the cell editor, <em>Tools</em> holds batch edits. Search and
            replace swaps the base object, enable parent, layer or persistence of the selected reference, every
            reference in the cell, or every loaded cell that uses a chosen base. Preview shows the count first;
            All loaded cells asks you to confirm because it writes across the whole load order.</p>
          <p><strong>Pack-In and static collections.</strong> In <em>Tools</em>, add the selected reference to the
            list one at a time, or gather every reference of a chosen base in the cell. Check members shows what
            the collection will hold; a static collection refuses any member that is not a static or movable
            static. Create writes the SCOL, or the PKIN with its hidden content cell, and can swap the originals
            for one placed reference. A new static collection has no combined mesh until the CK builds one.</p>
          <p><strong>Rooms, portals, occlusion and multibounds.</strong> In <em>Tools</em>, pick a kind, set the
            position and rotation (degrees) and press Create to place a room bounds marker, a portal between two
            rooms, an occlusion plane, an occlusion box or a multibound volume in the current cell. An occlusion box
            places six plane markers on the faces of a box, each linked to its four neighbours; its sizes are half
            extents, so 512 makes a box 1024 wide. Use selected position copies the
            selected reference. Multibound membership puts the selected reference in a chosen multibound or clears it.</p>
          <p><strong>Primitives.</strong> In <em>Tools</em>, Primitives places a box, sphere or plane with the
            chosen size and colour. The base is any activator; leave it empty to use the default empty trigger.
            Sizes are half extents, so a size of 64 makes a shape 128 wide.</p>
          <p><strong>Workshop setup.</strong> In <em>Tools</em>, choose the workbench and its build-area primitive
            from the selection, then Validate. It checks the workbench base, a location, a primitive linked to the
            workbench with the workshop keyword, and lists the other workshop keywords it finds. Fix what can be
            fixed sets the location and creates or links the primitive when you gave it what it needs.</p>
          <p><strong>Model preview.</strong> A record with a model (MODL, or the world model of armor) shows <em>Model preview</em> above its fields. Open it to see the winning version's model; drag to orbit and use the wheel to zoom. It stays open for the next record until you close it.</p>
          <p><strong>Favourites.</strong> Star a record in the right-hand rail and it appears under
            FAVOURITES at the top of the Explorer.</p>
          <p><strong>Worldspace and regions.</strong> Load an exterior cell and open its World tab to edit the
            worldspace (parent, climate, water, default heights, map data, flags). Below it the region editor
            draws every region of the worldspace on the cell grid: click a region, drag its points, drag an edge
            to add a point, right-click a point to delete it, and edit its weather, sound, map, object and grass
            entries. Edits go to the patch plugin you choose.</p>
          <p><strong>Landscape.</strong> Load an exterior cell and press <code>H</code> in the cell viewport (or
            use the Terrain tab) to edit its terrain: raise, lower, flatten and smooth the height, paint
            textures and paint vertex colours with an adjustable radius, falloff and strength. Hold{' '}
            <code>Alt</code> to orbit while the mode is on. Each quadrant shows its texture count out of 6;
            a full quadrant takes no new texture. Every stroke is one edit in the patch plugin you choose.</p>
          <p><strong>Search</strong> is <code>Ctrl</code>+<code>K</code>, or the box at the top.</p>
          <p><strong>Find Text</strong> is <code>Ctrl</code>+<code>Shift</code>+<code>F</code>. It searches EditorIDs, names, descriptions and other strings in every record, plus the Papyrus sources, and you can stop it at any time. The References tab on a record groups every cell, quest, leveled list and script that uses it.</p>
          <p><strong>Flags.</strong> The File Header panel has ESM, ESL and Localized checkboxes. A record&apos;s
            Flags section lists its named header flags; selected placed references can be set or cleared as
            Visible When Distant, and the File Header panel can set it on every exterior reference whose base has a
            distant LOD mesh (dry run first).</p>
          <p><strong>Check for errors</strong> is in the right-click menu of a record. It lists broken references, missing required fields, bad conditions and missing string IDs for the whole plugin, this record, or every record of its type. Filter the list, copy it, or click a row to open that record. When a link points at a reference that is not persistent, <strong>Make N target(s) persistent</strong> marks those references Persistent in the checked plugin, copying them in as overrides first when a master owns them, then checks again. Undo in the Cell panel takes it back.</p>
          <p><strong>When something looks wrong,</strong> the log is at{' '}
            <code>{LOG_PATH_WINDOWS}</code> on Windows (<code>{LOG_PATH_LINUX}</code> on Linux).
            A failed scan now says it failed, and an empty References tab means nothing references the record.</p>
          <p><strong>Report a bug</strong> at{' '}
            <a href={BUG_REPORT_URL} target="_blank" rel="noreferrer">{BUG_REPORT_URL}</a> and attach the log file.</p>
          <p><strong>Keyboard shortcuts</strong></p>
          <table className="help-shortcuts" aria-label="Keyboard shortcuts">
            <tbody>
              {HELP_SHORTCUTS.map(s => (
                <tr key={s.keys}><td><kbd>{s.keys}</kbd></td><td>{s.action}</td></tr>
              ))}
            </tbody>
          </table>
          <p><strong>Cell viewport hotkeys</strong> (Cell editor, click the viewport first)</p>
          <table className="help-shortcuts" aria-label="Cell viewport hotkeys">
            <tbody>
              {CELL_VIEW_HOTKEYS.map(s => (
                <tr key={s.keys}><td><kbd>{s.keys}</kbd></td><td>{s.action}</td></tr>
              ))}
            </tbody>
          </table>
          {onOpenTutorial && (
            <div style={{ marginTop: 12 }}>
              <button
                type="button"
                className="button button-primary"
                onClick={() => { onClose(); onOpenTutorial(); }}
              >
                <GraduationCap size={14} />
                <span>{t('tutorial.openFromHelp', { defaultValue: 'Open the Tutorial' })}</span>
              </button>
            </div>
          )}
          {onStartTour && (
            <div style={{ marginTop: 12 }}>
              <button
                type="button"
                className="button button-primary"
                onClick={() => { onClose(); onStartTour(); }}
              >
                <Compass size={14} />
                <span>Start Guided Walkthrough</span>
              </button>
            </div>
          )}
        </div>
      </div>
    </div>
  );
}
