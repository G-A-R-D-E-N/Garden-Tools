import { dispatchEdit, type ByEditKind, type HkxBehaviorEdit } from './behaviorAuthoringClient';

export const VARIABLE_TYPES = ['bool', 'int8', 'int16', 'int32', 'real'];

const fieldOwners: Record<number, string> = { 3: 'blender', 4: 'blend child', 5: 'clip' };

const DESCRIBERS: ByEditKind<void, string> = {
  add_transition: edit => `add transition on event ${edit.transition.event_id} to state id ${edit.transition.to_state_id}`,
  set_transition: edit => `change transition ${edit.index} to event ${edit.transition.event_id}, state id ${edit.transition.to_state_id}, priority ${edit.transition.priority}`,
  remove_transition: edit => `remove transition ${edit.index}`,
  add_event: edit => `add event ${edit.name}`,
  rename_event: edit => `rename event ${edit.index} to ${edit.name}`,
  set_event_flags: edit => `set flags of event ${edit.index} to ${edit.flags}`,
  remove_event: edit => `remove event ${edit.index} (renumber higher IDs)`,
  set_clip_animation: edit => `set animation of clip ${edit.index} to ${edit.name}`,
  add_variable: edit => `add ${VARIABLE_TYPES[edit.flags] ?? 'type ' + edit.flags} variable ${edit.name}`,
  rename_variable: edit => `rename variable ${edit.index} to ${edit.name}`,
  remove_variable: edit => `remove variable ${edit.index} (renumber higher indices)`,
  set_start_state: edit => `set start state of machine ${edit.state_machine} to state id ${edit.value}`,
  add_state: edit => `add state ${edit.name} (id ${edit.value}, generator node ${edit.node}) to machine ${edit.state_machine}`,
  remove_state: edit => `remove state ${edit.state} from machine ${edit.state_machine}`,
  set_binding: edit => `bind row ${edit.index} to variable ${edit.value}`,
  add_binding: edit => `bind ${edit.name} of owner ${edit.index} (kind ${edit.flags}) to variable ${edit.value}`,
  remove_binding: edit => `remove binding row ${edit.index}`,
  add_blend_child: edit => `add child (generator node ${edit.node}, weight ${edit.real}) to blender ${edit.index}`,
  remove_blend_child: edit => `remove blend child row ${edit.index}`,
  add_selector_child: edit => `add child (generator node ${edit.value}) to selector node ${edit.node}`,
  remove_selector_child: edit => `remove selector child edge ${edit.index}`,
  remove_subtree: edit => `remove unreferenced generator node ${edit.node}`,
  add_clip: edit => `create clip node ${edit.name} (${edit.secondary_name || 'Animations\\Idle.hkx'})`,
  add_blender: edit => `create blender node ${edit.name}`,
  add_selector: edit => `create selector node ${edit.name}`,
  add_modifier: edit => `create modifier node ${edit.name}`,
  set_generator_field: edit => `set ${edit.name} of ${fieldOwners[edit.flags] ?? 'owner ' + edit.flags} ${edit.index} to ${edit.real ?? edit.value}`,
};

export const describeEdit = (edit: HkxBehaviorEdit): string => dispatchEdit(DESCRIBERS, edit, undefined);
