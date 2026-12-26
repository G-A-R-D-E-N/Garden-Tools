const words = (list: string) => new Set(list.split(' '));

const UNPORTED_METHODS = new Map<string, ReadonlySet<string>>();

const PLACED_EDIT_KEYS = words(
  'transform scale editorId flags flagsFrom comments locationReference ownership enableParent linkedReferences teleport '
  + 'primitive openByDefault ignoredBySandbox lock layer scriptValues scriptArrays scriptStructure');

export const onRustHost = (): boolean =>
  !!(window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean }).__FO4IDE_HTTP_BRIDGE__;

export const isUnportedMethod = (target: string, method: string): boolean =>
  !!UNPORTED_METHODS.get(target)?.has(method);

export const unavailableReason = (target: string, method: string): string | undefined =>
  onRustHost() && isUnportedMethod(target, method) ? 'Not available in this host yet.' : undefined;

export function unsupportedPlacedEdit(changes: object | undefined): string | null {
  if (!changes || !onRustHost()) return null;
  const key = Object.keys(changes).find(name => !PLACED_EDIT_KEYS.has(name));
  return key ? `Editing ${key} is not available in this host yet.` : null;
}
