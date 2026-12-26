import { useEffect, useState, useId, useRef, type KeyboardEvent as ReactKeyboardEvent, type ReactNode } from 'react';
import {
  Search, Undo2, ChevronDown, ChevronRight, Plus, Box, Clapperboard, Hash, Link2, MessageSquare, Music, Play,
} from 'lucide-react';
import { getBackend, type Backend } from '../../core/backend';
import { useFo4SchemaVersion } from '../../core/fo4Schema';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import RecordPicker from '../../panels/record/RecordPicker';
import { errorText } from '../../core/errors';
import { EditorTabPanel, EditorTabs } from '../EditorTabs';
import { friendlyError, type FriendlyMessage } from '../friendlyErrors';
import ReadOnlyFieldset from '../ReadOnlyFieldset';
import { useReadOnly } from '../readOnlyContext';
import { useUndoStack, type UndoEntry } from '../useUndoStack';
import { SceneActionsPanel, SceneActorsPanel, ScenePhasesPanel, SceneSettingsForm, Notice } from './ScenePanels';
import FragmentCodeForm, { type FragmentFolders, type FragmentWrite } from '../FragmentCodeForm';
import {
  readConditions, sceneChanges, writeConditions, type Run, parseScene, typeLabel, type ConditionsTarget,
  type SceneDto, type Selection, NO_FILTER, NO_NAMES, questAliasNames, sanitizeFilter, sceneCrumbs, sceneTabItems,
  tabForSelection, type ActionFilter, type SceneTab, ACTION_TYPES, actionTitle, plural, actionDetail, aliasTitle,
  actorOf, outline, phaseLabel, actionColumns, actionsUsingActor, actorName, phaseName, type SceneAction,
  fragmentSlotTarget, sceneFragmentSlots, UnrevertableChange, type SceneChanges,
} from './sceneModel';
import './scene.css';

interface Props {
  sceneKey: string | null;
  plugin: string;
  onPickScene: (formKey: string, plugin: string) => void;
}

function useSceneData(b: Backend | null, plugin: string, sceneKey: string | null) {
  const [scene, setScene] = useState<SceneDto | null>(null);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [filter, setFilter] = useState<ActionFilter>(NO_FILTER);
  const [revision, setRevision] = useState(0);
  const [aliasSource, setAliasSource] = useState<{ quest: string; names: ReadonlyMap<number, string> }>({ quest: '', names: NO_NAMES });
  const parentQuest = scene?.parentQuest ?? '';
  const names = aliasSource.quest === parentQuest ? aliasSource.names : NO_NAMES;

  const load = () => {
    if (!b || !sceneKey) return Promise.resolve();
    return Promise.resolve()
      .then(() => b.GetScene(plugin, sceneKey))
      .then(raw => {
        const next = parseScene(raw);
        setScene(next);
        setFilter(current => sanitizeFilter(next, current));
        setLoadError(null);
      })
      .catch(e => setLoadError(errorText(e)))
      .finally(() => setRevision(current => current + 1));
  };

  useEffect(() => { void load(); }, [b, sceneKey, plugin]); /* eslint-disable-line react-hooks/exhaustive-deps */

  useEffect(() => {
    let live = true;
    if (b && parentQuest) {
      Promise.resolve()
        .then(() => b.GetQuestAliases(plugin, parentQuest))
        .then(raw => { if (live) setAliasSource({ quest: parentQuest, names: questAliasNames(raw) }); })
        .catch(() => undefined);
    }
    return () => { live = false; };
  }, [b, plugin, parentQuest]);

  return { scene, loadError, revision, filter, setFilter, names, load };
}

function useSceneSelection() {
  const [selection, setSelection] = useState<Selection>(null);
  const [tab, setTab] = useState<SceneTab>('overview');
  const select = (next: Selection) => {
    setSelection(next);
    if (!next) return;
    const nextTab = tabForSelection(next);
    setTab(nextTab);
    document.getElementById(`scene-tab-${nextTab}`)?.focus();
  };
  return { selection, tab, setTab, select };
}

interface CommandContext {
  b: Backend | null;
  plugin: string;
  sceneKey: string | null;
  load: () => Promise<void>;
  select: (next: Selection) => void;
  push: (entry: UndoEntry) => void;
}

function useSceneCommands({ b, plugin, sceneKey, load, select, push }: CommandContext) {
  const [failure, setFailure] = useState<FriendlyMessage | null>(null);
  const [conditions, setConditions] = useState<ConditionsTarget | null>(null);
  const fail = (e: unknown) => setFailure(friendlyError(errorText(e)));

  const replay = (step: () => Promise<void>) => async () => {
    setFailure(null);
    try {
      await step();
      return true;
    } catch (e) {
      fail(e);
      if (e instanceof UnrevertableChange) return false;
      throw e;
    } finally {
      await load();
    }
  };

  const run: Run = (change, after) => {
    setFailure(null);
    change.apply()
      .then(() => {
        push({ label: change.label, undo: replay(change.revert), redo: replay(change.apply) });
        if (after !== undefined) select(after);
      })
      .catch(fail)
      .finally(load);
  };

  const openConditions = async (path: string, label: string) => {
    if (!b || !sceneKey) return;
    try {
      setConditions({ path, label, rows: await readConditions(b, plugin, sceneKey, path) });
    } catch (e) {
      fail(e);
    }
  };

  const conditionsSaved = async () => {
    const target = conditions;
    setConditions(null);
    if (!b || !sceneKey || !target) return;
    try {
      const next = await readConditions(b, plugin, sceneKey, target.path);
      push({
        label: 'Change conditions',
        undo: replay(() => writeConditions(b, plugin, sceneKey, target.path, target.rows)),
        redo: replay(() => writeConditions(b, plugin, sceneKey, target.path, next)),
      });
    } catch (e) {
      fail(e);
    }
    await load();
  };

  const writeFragment = b && sceneKey
    ? async (fragment: FragmentWrite): Promise<boolean> => {
      const { phase, end } = fragmentSlotTarget(fragment.slot);
      setFailure(null);
      try {
        await b.SetSceneFragmentCode(plugin, sceneKey, phase, end, fragment.scriptName, fragment.outputDir,
          fragment.importsDir, fragment.code, fragment.kmyQuest);
        return true;
      } catch (e) {
        fail(e);
        return false;
      } finally {
        await load();
      }
    }
    : null;

  const closeConditions = () => setConditions(null);
  return { failure, run, conditions, openConditions, closeConditions, conditionsSaved, writeFragment };
}

export default function SceneWorkspace({ sceneKey, plugin, onPickScene }: Props) {
  useFo4SchemaVersion();
  const b = getBackend() ?? null;
  const { push, undo, redo, canUndo, canRedo, scopeRef, onKeyDown } = useUndoStack();
  const data = useSceneData(b, plugin, sceneKey);
  const view = useSceneSelection();
  const commands = useSceneCommands({ b, plugin, sceneKey, load: data.load, select: view.select, push });
  const [picking, setPicking] = useState(false);
  const [fragmentFolders, setFragmentFolders] = useState<FragmentFolders>({ outputDir: '', importsDir: '' });
  const readOnly = useReadOnly();
  const changes = b && sceneKey ? sceneChanges(b, plugin, sceneKey) : null;
  const { scene, loadError } = data;
  const { failure, conditions } = commands;

  return (
    <section ref={scopeRef} tabIndex={-1} className="scene-workspace" onKeyDown={readOnly ? undefined : onKeyDown}>
      <SceneToolbar sceneKey={sceneKey} scene={scene} history={{ undo, redo, canUndo, canRedo }}
        onPick={() => setPicking(true)} />
      {!b && <Notice tone="warning">The backend is not connected, so scenes cannot be read or changed.</Notice>}
      {failure && (
        <Notice tone="warning">
          {failure.text}
          {failure.details && <details><summary>Technical details</summary><pre>{failure.details}</pre></details>}
        </Notice>
      )}
      {loadError && <Notice tone="warning">This scene could not be opened. {loadError}</Notice>}
      {!sceneKey && <div className="editor-empty">Pick a scene to see its phases, actors and actions.</div>}
      {sceneKey && !scene && !loadError && <div className="scene-note">Loading the scene...</div>}
      {scene && changes && (
        <SceneBody scene={scene} changes={changes} data={data} view={view} commands={commands}
          folders={fragmentFolders} onFolders={setFragmentFolders} />
      )}
      {picking && (
        <RecordPicker title="Scene" refType="SCEN" refTypes="SCEN"
          onPick={(formKey, pickedPlugin) => { setPicking(false); onPickScene(formKey, pickedPlugin); }}
          onClose={() => setPicking(false)} />
      )}
      {conditions && b && sceneKey && (
        <ConditionsEditor plugin={plugin} record={sceneKey} path={conditions.path} label={conditions.label}
          onClose={commands.closeConditions} onSaved={() => { void commands.conditionsSaved(); }} />
      )}
    </section>
  );
}

function SceneToolbar({ sceneKey, scene, history, onPick }: {
  sceneKey: string | null;
  scene: SceneDto | null;
  history: Pick<ReturnType<typeof useUndoStack>, 'undo' | 'redo' | 'canUndo' | 'canRedo'>;
  onPick: () => void;
}) {
  const readOnly = useReadOnly();
  const whenWritable = (action: () => void) => () => { if (!readOnly) action(); };
  const { undo, redo, canUndo, canRedo } = history;
  return (
    <div className="scene-toolbar">
      <button type="button" className="sidebar-action-btn" onClick={onPick}>
        <Search size={14} /> {sceneKey ? 'Open another scene' : 'Pick a scene'}
      </button>
      <button type="button" className="sidebar-action-btn" onClick={whenWritable(undo)} disabled={!canUndo && !readOnly}
        aria-disabled={readOnly} title="Undo the last change (Ctrl+Z)"><Undo2 size={14} /> Undo</button>
      <button type="button" className="sidebar-action-btn" onClick={whenWritable(redo)} disabled={!canRedo && !readOnly}
        aria-disabled={readOnly} title="Redo the change (Ctrl+Y)">Redo</button>
      {scene && <span className="scene-title">{scene.editorId || scene.formKey}</span>}
    </div>
  );
}

const selectedIndex = (selection: Selection, kind: 'phase' | 'actor' | 'action'): number | null =>
  selection?.kind === kind ? selection.index : null;

function SceneBody({ scene, changes, data, view, commands, folders, onFolders }: {
  scene: SceneDto;
  changes: SceneChanges;
  data: ReturnType<typeof useSceneData>;
  view: ReturnType<typeof useSceneSelection>;
  commands: ReturnType<typeof useSceneCommands>;
  folders: FragmentFolders;
  onFolders: (folders: FragmentFolders) => void;
}) {
  const { revision, filter, setFilter, names } = data;
  const { selection, tab, setTab, select } = view;
  const { run, openConditions, writeFragment } = commands;
  return (
    <>
      {scene.structureError && <Notice tone="warning">{scene.structureError}</Notice>}
      <nav className="scene-breadcrumb" aria-label="Breadcrumb">
        {sceneCrumbs(scene, selection, tab, names).join(' › ')}
      </nav>
      <div className="scene-tabbar">
        <div className="scene-tabbar-tabs">
          <EditorTabs tabs={sceneTabItems(scene)} active={tab} onChange={id => setTab(id as SceneTab)}
            ariaLabel="Scene sections" idPrefix="scene" />
        </div>
        <AddMenu phaseCount={scene.phases.length}
          onAddPhase={() => run(changes.addPhase(scene.phases.length), { kind: 'phase', index: scene.phases.length })}
          onAddActor={() => run(changes.addActor(scene.actors.length), { kind: 'actor', index: scene.actors.length })}
          onAddAction={type => run(changes.addAction(scene.actions.length, type, {
            name: typeLabel(type),
            actorAlias: scene.actors[0]?.alias ?? -1,
            startPhase: 0,
            endPhase: 0,
          }), { kind: 'action', index: scene.actions.length })} />
      </div>
      <div className="scene-tabpanels">
        <EditorTabPanel id="overview" idPrefix="scene" active={tab === 'overview'}>
          <div className="scene-tab-body">
            <SceneOverview scene={scene} names={names} selection={selection} onSelect={select} />
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="timeline" idPrefix="scene" active={tab === 'timeline'}>
          <div className="scene-tab-body">
            {tab === 'timeline' && <SceneTimeline scene={scene} selection={selection} onSelect={select} />}
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="phases" idPrefix="scene" active={tab === 'phases'}>
          <div className="scene-tab-body">
            <ScenePhasesPanel scene={scene} selected={selectedIndex(selection, 'phase')} revision={revision} changes={changes}
              run={run} onSelect={index => select({ kind: 'phase', index })} onOpenConditions={openConditions} />
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="actors" idPrefix="scene" active={tab === 'actors'}>
          <div className="scene-tab-body">
            <SceneActorsPanel scene={scene} selected={selectedIndex(selection, 'actor')} revision={revision} names={names}
              changes={changes} run={run} onSelect={index => select({ kind: 'actor', index })} />
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="actions" idPrefix="scene" active={tab === 'actions'}>
          <div className="scene-tab-body">
            <SceneActionsPanel scene={scene} selected={selectedIndex(selection, 'action')} revision={revision} filter={filter}
              names={names} changes={changes} run={run} active={tab === 'actions'} onFilter={setFilter}
              onSelect={index => select({ kind: 'action', index })} />
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="fragments" idPrefix="scene" active={tab === 'fragments'}>
          <div className="scene-tab-body">
            <SceneFragments scene={scene} folders={folders} onFolders={onFolders} write={writeFragment} />
          </div>
        </EditorTabPanel>
        <EditorTabPanel id="settings" idPrefix="scene" active={tab === 'settings'}>
          <div className="scene-tab-body">
            <ReadOnlyFieldset>
              <SceneSettingsForm key={`scene-${revision}`} scene={scene} changes={changes} run={run}
                onOpenConditions={openConditions} />
            </ReadOnlyFieldset>
          </div>
        </EditorTabPanel>
      </div>
    </>
  );
}

interface SceneFragmentsProps {
  scene: SceneDto;
  folders: FragmentFolders;
  onFolders: (folders: FragmentFolders) => void;
  write: ((fragment: FragmentWrite) => Promise<boolean>) | null;
}

export function SceneFragments({ scene, folders, onFolders, write }: SceneFragmentsProps) {
  const slots = sceneFragmentSlots(scene);
  const bound = slots.filter(slot => slot.bound);
  return (
    <section className="scene-fragments" aria-label="Scene fragments">
      {bound.length === 0
        ? <p className="fragment-note">No script fragment is attached to this scene or its phases.</p>
        : (
          <ul className="fragment-list" aria-label="Attached fragments">
            {bound.map(slot => <li key={slot.id}>{slot.label}: {slot.bound?.script} · {slot.bound?.function}</li>)}
          </ul>
        )}
      <FragmentCodeForm key={scene.formKey} slots={slots} initialSlot="-1:0"
        defaultScript={`SF_${scene.formKey.split(':')[0]}`} owner="scene"
        placeholder="The scene has no akSpeaker. Use GetOwningQuest(), for example: GetOwningQuest().SetStage(20)"
        helpTopic="scene-fragment" folders={folders} onFolders={onFolders} write={write} />
    </section>
  );
}

interface AddMenuProps {
  phaseCount: number;
  onAddPhase: () => void;
  onAddActor: () => void;
  onAddAction: (type: number) => void;
}

const ACTION_ITEM = 2;

const menuItems = (group: HTMLElement | null): HTMLElement[] =>
  group
    ? Array.from(group.children).filter((child): child is HTMLElement => child.getAttribute('role') === 'menuitem')
    : [];

function useAddMenu() {
  const [open, setOpen] = useState(false);
  const [typesOpen, setTypesOpen] = useState(false);
  const rootRef = useRef<HTMLDivElement>(null);
  const triggerRef = useRef<HTMLButtonElement>(null);
  const menuRef = useRef<HTMLDivElement>(null);
  const typesRef = useRef<HTMLDivElement>(null);
  const focusTypesRef = useRef(false);

  useEffect(() => {
    if (open) menuItems(menuRef.current)[0]?.focus();
  }, [open]);

  useEffect(() => {
    if (!typesOpen || !focusTypesRef.current) return;
    focusTypesRef.current = false;
    menuItems(typesRef.current)[0]?.focus();
  }, [typesOpen]);

  useEffect(() => {
    if (!open) return;
    const onPointer = (event: MouseEvent) => {
      if (!rootRef.current?.contains(event.target as Node)) {
        setOpen(false);
        setTypesOpen(false);
      }
    };
    const onKey = (event: KeyboardEvent) => {
      if (event.key !== 'Escape') return;
      if (typesOpen) {
        menuItems(menuRef.current)[ACTION_ITEM]?.focus();
        setTypesOpen(false);
      } else {
        setOpen(false);
        triggerRef.current?.focus();
      }
    };
    document.addEventListener('mousedown', onPointer);
    document.addEventListener('keydown', onKey);
    return () => {
      document.removeEventListener('mousedown', onPointer);
      document.removeEventListener('keydown', onKey);
    };
  }, [open, typesOpen]);

  const closeMenu = (restoreFocus: boolean) => {
    setOpen(false);
    setTypesOpen(false);
    if (restoreFocus) triggerRef.current?.focus();
  };

  const openTypes = () => {
    if (typesOpen) menuItems(typesRef.current)[0]?.focus();
    else {
      focusTypesRef.current = true;
      setTypesOpen(true);
    }
  };

  return { open, setOpen, typesOpen, setTypesOpen, rootRef, triggerRef, menuRef, typesRef, closeMenu, openTypes };
}

interface MenuKeyTarget {
  menu: HTMLElement | null;
  types: HTMLElement | null;
  blocked: boolean;
  openTypes: () => void;
  closeTypes: () => void;
}

function handleMenuKey(event: ReactKeyboardEvent<HTMLDivElement>, { menu, types, blocked, openTypes, closeTypes }: MenuKeyTarget) {
  const inTypes = types?.contains(event.target as Node) ?? false;
  const items = menuItems(inTypes ? types : menu);
  const at = items.indexOf(event.target as HTMLElement);
  const go = (to: number) => items[(to + items.length) % items.length]?.focus();
  if (event.key === 'ArrowDown') go(at + 1);
  else if (event.key === 'ArrowUp') go(at - 1);
  else if (event.key === 'Home') go(0);
  else if (event.key === 'End') go(items.length - 1);
  else if (event.key === 'ArrowRight' && !inTypes && !blocked && at === ACTION_ITEM) openTypes();
  else if (event.key === 'ArrowLeft' && inTypes) {
    menuItems(menu)[ACTION_ITEM]?.focus();
    closeTypes();
  } else return;
  event.preventDefault();
}

export function AddMenu({ phaseCount, onAddPhase, onAddActor, onAddAction }: AddMenuProps) {
  const { open, setOpen, typesOpen, setTypesOpen, rootRef, triggerRef, menuRef, typesRef, closeMenu, openTypes } = useAddMenu();
  const [cursor, setCursor] = useState(0);
  const [typeCursor, setTypeCursor] = useState(0);
  const menuId = useId();
  const hintId = useId();
  const noPhase = phaseCount === 0;
  const readOnly = useReadOnly();
  const blocked = readOnly || noPhase;

  const finish = (add: () => void) => {
    if (readOnly) return;
    closeMenu(true);
    add();
  };

  const toggle = () => {
    if (open) closeMenu(false);
    else setOpen(true);
  };

  const onTriggerKey = (event: ReactKeyboardEvent<HTMLButtonElement>) => {
    if (event.key !== 'ArrowDown' || open) return;
    event.preventDefault();
    setOpen(true);
  };

  const onMenuKey = (event: ReactKeyboardEvent<HTMLDivElement>) => handleMenuKey(event, {
    menu: menuRef.current, types: typesRef.current, blocked, openTypes, closeTypes: () => setTypesOpen(false),
  });

  return (
    <div className="scene-add" ref={rootRef}
      onBlur={event => { if (!rootRef.current?.contains(event.relatedTarget as Node | null)) closeMenu(false); }}>
      <button ref={triggerRef} type="button" className="sidebar-action-btn" aria-haspopup="menu" aria-expanded={open}
        aria-controls={menuId} onClick={toggle} onKeyDown={onTriggerKey}>
        <Plus size={14} /> Add <ChevronDown size={14} aria-hidden="true" />
      </button>
      {open && (
        <div id={menuId} ref={menuRef} role="menu" tabIndex={-1} aria-label="Add to scene" className="scene-add-menu"
          onKeyDown={onMenuKey}>
          <button type="button" role="menuitem" aria-disabled={readOnly} tabIndex={cursor === 0 ? 0 : -1}
            onFocus={() => setCursor(0)} onClick={() => finish(onAddPhase)}>Add phase</button>
          <button type="button" role="menuitem" aria-disabled={readOnly} tabIndex={cursor === 1 ? 0 : -1}
            onFocus={() => setCursor(1)} onClick={() => finish(onAddActor)}>Add actor</button>
          <button type="button" role="menuitem" aria-haspopup="menu" aria-expanded={typesOpen}
            aria-disabled={blocked} aria-describedby={noPhase ? hintId : undefined}
            tabIndex={cursor === ACTION_ITEM ? 0 : -1} onFocus={() => setCursor(ACTION_ITEM)}
            onClick={() => { if (!blocked) setTypesOpen(current => !current); }}>
            Add action
            {noPhase && <span id={hintId} className="scene-add-hint">Add a phase first</span>}
            <ChevronRight size={14} aria-hidden="true" />
          </button>
          {typesOpen && !blocked && (
            <div ref={typesRef} role="group" tabIndex={-1} aria-label="Action type" className="scene-add-types">
              {ACTION_TYPES.map((entry, index) => (
                <button key={entry.type} type="button" role="menuitem" tabIndex={typeCursor === index ? 0 : -1}
                  onFocus={() => setTypeCursor(index)} onClick={() => finish(() => onAddAction(entry.type))}>
                  {entry.label}
                </button>
              ))}
            </div>
          )}
        </div>
      )}
    </div>
  );
}

interface SceneOverviewProps {
  scene: SceneDto;
  names: ReadonlyMap<number, string>;
  selection: Selection;
  onSelect: (selection: NonNullable<Selection>) => void;
}

export function SceneOverview({ scene, names, selection, onSelect }: SceneOverviewProps) {
  const groups = outline(scene);
  return (
    <section className="scene-overview" aria-label="Overview">
      <div className="scene-overview-head">
        <h4>{scene.editorId || scene.formKey}</h4>
        <dl className="scene-facts">
          <div>
            <dt>Form key</dt>
            <dd>{scene.formKey}</dd>
          </div>
          <div>
            <dt>Quest</dt>
            <dd>{scene.parentQuest || 'None'}</dd>
          </div>
        </dl>
      </div>
      <ul className="scene-stats" aria-label="Summary">
        <li>{plural(scene.phases.length, 'phase', 'phases')}</li>
        <li>{plural(scene.actors.length, 'actor', 'actors')}</li>
        <li>{plural(scene.actions.length, 'action', 'actions')}</li>
      </ul>
      {scene.phases.length === 0 && (
        <div className="scene-note">This scene has no phases yet. Use Add in the tab bar to start it.</div>
      )}
      <ol className="scene-outline" aria-label="Outline">
        {groups.map(group => {
          const phase = group.phase;
          return (
            <li key={phase ? phase.index : 'loose'} className="scene-outline-group">
              {phase ? (
                <button type="button" className="scene-outline-head"
                  onClick={() => onSelect({ kind: 'phase', index: phase.index })}>
                  {phaseLabel(phase)}
                </button>
              ) : (
                <span className="scene-outline-head">Actions not in a phase</span>
              )}
              {group.actions.length === 0 && phase && <span className="scene-note">No actions in this phase.</span>}
              <ul className="scene-outline-actions">
                {group.actions.map(action => {
                  const detail = actionDetail(action);
                  const selected = selection?.kind === 'action' && selection.index === action.index;
                  return (
                    <li key={action.index}>
                      <button type="button" className={`scene-outline-row${selected ? ' is-selected' : ''}`}
                        onClick={() => onSelect({ kind: 'action', index: action.index })}>
                        <span className="scene-outline-actor">{aliasTitle(actorOf(action), names)}</span>
                        <span className="scene-outline-type">{typeLabel(action.type)}</span>
                        <span className="scene-outline-text">{actionTitle(action)}</span>
                        {detail && <span className="scene-outline-detail">{detail}</span>}
                      </button>
                    </li>
                  );
                })}
              </ul>
            </li>
          );
        })}
      </ol>
    </section>
  );
}

const ICONS = [MessageSquare, Box, Hash, Play, Clapperboard, Link2, Music] as const;

interface SceneTimelineProps {
  scene: SceneDto;
  selection: Selection;
  onSelect: (selection: Selection) => void;
}

export function SceneTimeline({ scene, selection, onSelect }: SceneTimelineProps) {
  const phaseCount = scene.phases.length;
  if (phaseCount === 0) {
    return (
      <section className="scene-timeline" aria-label="Timeline">
        <div className="scene-note">This scene has no phases yet. Click Add phase to make the first column.</div>
      </section>
    );
  }
  const columns = `9rem repeat(${phaseCount}, minmax(7rem, 1fr))`;
  const unassigned = scene.actions.filter(action => !scene.actors.some(actor => actor.alias === action.actorAlias));

  const block = (action: SceneAction) => {
    const span = actionColumns(action, phaseCount);
    if (!span) return null;
    const Icon = ICONS[action.type] ?? Box;
    const selected = selection?.kind === 'action' && selection.index === action.index;
    const where = span.first === span.last ? `phase ${span.first + 1}` : `phases ${span.first + 1} to ${span.last + 1}`;
    return (
      <button key={action.index} type="button" className={`scene-block scene-type-${action.type}${selected ? ' is-selected' : ''}`}
        style={{ gridColumn: `${span.first + 2} / ${span.last + 3}` }}
        aria-label={`${typeLabel(action.type)}: ${actionTitle(action)}, ${where}`}
        onClick={() => onSelect({ kind: 'action', index: action.index })}>
        <Icon size={12} aria-hidden="true" />
        <span>{actionTitle(action)}</span>
      </button>
    );
  };

  const row = (key: string, label: string, head: ReactNode, actions: SceneAction[]) => (
    <div key={key} role="row" className="scene-row" aria-label={label} style={{ gridTemplateColumns: columns }}>
      <div className="scene-row-head" style={{ gridColumn: '1' }}>{head}</div>
      {actions.map(block)}
    </div>
  );

  return (
    <section className="scene-timeline" aria-label="Timeline">
      <div role="row" className="scene-row scene-row-phases" aria-label="Phases" style={{ gridTemplateColumns: columns }}>
        <div className="scene-corner" style={{ gridColumn: '1' }}>Actor</div>
        {scene.phases.map(phase => {
          const selected = selection?.kind === 'phase' && selection.index === phase.index;
          const unreadable = phase.startConditionsUnreadable || phase.completionConditionsUnreadable;
          return (
            <button key={phase.index} type="button" className={`scene-phase-head${selected ? ' is-selected' : ''}`}
              aria-label={phaseName(phase)} onClick={() => onSelect({ kind: 'phase', index: phase.index })}>
              <span className="scene-phase-title">{phaseName(phase)}</span>
              {(phase.questStageOnStart ?? 0) !== 0 && (
                <span className="scene-phase-meta">Stage {phase.questStageOnStart} on start</span>
              )}
              {unreadable && <span className="scene-badge scene-badge-warning">Conditions unreadable</span>}
            </button>
          );
        })}
      </div>
      {scene.actors.map(actor => {
        const selected = selection?.kind === 'actor' && selection.index === actor.index;
        return row(`actor-${actor.index}`, actorName(actor),
          <button type="button" className={`scene-actor-head${selected ? ' is-selected' : ''}`}
            onClick={() => onSelect({ kind: 'actor', index: actor.index })}>{actorName(actor)}</button>,
          actionsUsingActor(scene, actor.alias));
      })}
      {unassigned.length > 0 && row('unassigned', 'No actor', <span className="scene-actor-head">No actor</span>, unassigned)}
      {scene.actors.length === 0 && (
        <div className="scene-note">No actors yet. An actor is one quest alias that takes part in the scene. Click Add actor.</div>
      )}
    </section>
  );
}
