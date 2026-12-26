import type { ReactNode } from 'react';
import type { PapyrusDiagnostic, PapyrusSignature } from '../../core/backend';

export type Mode = 'decompile' | 'compile' | 'lookup' | 'analyze';
export type LookupKind = 'function' | 'script';
export type Engine = 'auto' | 'builtin' | 'creationkit';

export function mergeDiagnostics(a: PapyrusDiagnostic[], b: PapyrusDiagnostic[]): PapyrusDiagnostic[] {
  const seen = new Set<string>();
  return [...a, ...b].filter(d => {
    const key = `${d.code}:${d.start}`;
    if (seen.has(key)) return false;
    seen.add(key);
    return true;
  });
}

export function signatureLabel(sig: PapyrusSignature, active: number): ReactNode {
  let from = sig.label.indexOf('(') + 1;
  for (let i = 0; i <= active && i < sig.parameters.length; i++) {
    const param = sig.parameters[i].label;
    const at = sig.label.indexOf(param, from);
    if (at < 0) break;
    if (i === active) {
      return <>{sig.label.slice(0, at)}<strong>{param}</strong>{sig.label.slice(at + param.length)}</>;
    }
    from = at + param.length;
  }
  return sig.label;
}

export function isLookupError(text: string): boolean {
  if (!text) return false;
  if (text.charCodeAt(0) === 0x91) return true;
  return /^(No .* found for|Provide a|Error:)/i.test(text) || /is defined on multiple scripts/.test(text);
}

export function makeLookupBanner(text: string): { kind: 'ok' | 'error'; text: string } {
  return isLookupError(text) ? { kind: 'error', text: 'Lookup failed -- see output' } : { kind: 'ok', text: 'Done' };
}

export function bannerKind(text: string): 'ok' | 'warn' | 'error' {
  if (/\b0 failed\b/.test(text) || /Compilation succeeded/.test(text) || /^SAVED ->/m.test(text)) {
    if (/\b([1-9]\d*) failed\b/.test(text)) return 'warn';
    return 'ok';
  }
  if (/NOT SAVED/.test(text)) return 'warn';
  if (/FAILED|error|cannot|unknown|not a function|not found/i.test(text)) return 'error';
  return 'ok';
}

export function makeBanner(text: string, mode: Mode): { kind: 'ok' | 'warn' | 'error'; text: string } {
  const result = text.split('\n').find(l => l.startsWith('RESULT:'));
  if (result) {
    const failed = (text.match(/(\d+)\s+failed/) || [])[1];
    const kind = failed && failed !== '0' ? 'warn' : 'ok';
    return { kind, text: result.replace('RESULT:', '').trim() };
  }
  if (/^SAVED ->/m.test(text)) return { kind: 'ok', text: text.split('\n').find(l => l.startsWith('SAVED ->'))!.replace('SAVED ->', 'Saved:').trim() };
  if (/NOT SAVED/.test(text)) return { kind: 'warn', text: 'Not saved -- shown below only. Tick "Write files to disk" or set an Output folder.' };
  const k = bannerKind(text);
  return { kind: k, text: k === 'error' ? (mode === 'compile' ? 'Compile failed -- see output' : 'Failed -- see output') : 'Done' };
}

const PSC_KEYWORDS = new Set(['scriptname', 'extends', 'import', 'function', 'endfunction', 'event', 'endevent',
  'if', 'else', 'elseif', 'endif', 'while', 'endwhile', 'return', 'property', 'endproperty', 'auto', 'autoreadonly',
  'const', 'native', 'global', 'self', 'parent', 'none', 'true', 'false', 'as', 'is', 'new', 'state', 'endstate',
  'struct', 'endstruct', 'group', 'endgroup', 'mandatory', 'hidden', 'conditional']);
const PSC_TYPES = new Set(['int', 'float', 'bool', 'string', 'var', 'actor', 'form', 'quest', 'objectreference',
  'scriptobject', 'message', 'keyword', 'perk', 'weapon', 'armor', 'potion', 'spell', 'globalvariable', 'activemagiceffect']);

export function renderHighlighted(text: string, mode: Mode, assembly: boolean) {
  if (text.length > 200000) return text;
  const lines = text.replace(/\r/g, '').split('\n');
  const sourceMode = mode === 'decompile' && !assembly;
  return lines.map((line, i) => {
    if (!sourceMode) {
      let cls = '';
      if (/error|cannot|unknown|FAILED|No output|is not a function|DEPENDENCY HELP/i.test(line)) cls = 'tk-err';
      else if (/succeeded|^RESULT:.*0 failed|^SAVED ->|^OUTPUT:/i.test(line)) cls = 'tk-ok';
      else if (new RegExp('RESULT:|Nexus:|https?:\\/\\/', 'i').test(line)) cls = 'tk-key';
      return <div key={i} className={cls}>{line || ' '}</div>;
    }
    return <div key={i}>{tokenizePsc(line)}</div>;
  });
}

function tokenizePsc(line: string) {
  const out: ReactNode[] = [];
  let code = line, comment = '';
  const semi = line.indexOf(';');
  if (semi >= 0) { code = line.slice(0, semi); comment = line.slice(semi); }
  const re = /("(?:[^"\\]|\\.)*")|([A-Za-z_][A-Za-z0-9_]*)|(\s+)|([^\sA-Za-z0-9_"]+)/g;
  let m: RegExpExecArray | null; let k = 0;
  while ((m = re.exec(code)) !== null) {
    if (m[1]) out.push(<span key={k++} className="tk-str">{m[1]}</span>);
    else if (m[2]) {
      const low = m[2].toLowerCase();
      if (PSC_KEYWORDS.has(low)) out.push(<span key={k++} className="tk-key">{m[2]}</span>);
      else if (PSC_TYPES.has(low)) out.push(<span key={k++} className="tk-type">{m[2]}</span>);
      else out.push(<span key={k++}>{m[2]}</span>);
    }
    else out.push(<span key={k++}>{m[3] || m[4]}</span>);
  }
  if (comment) out.push(<span key={k} className="tk-comment">{comment}</span>);
  return out.length ? out : ' ';
}

export function errorText(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}

export function writtenSource(result: string): string {
  return /^Wrote (.+\.psc)\r?\n/.exec(result)?.[1] ?? '';
}

function parentFolder(p: string): string {
  return p.replace(/[\\/][^\\/]*$/, '');
}

function rootAbove(folder: string, spaces: string[]): string {
  const segments = folder.split(/[\\/]/);
  const cut = segments.length - spaces.length;
  if (!spaces.length || cut < 1 || !spaces.every((space, i) => space.toLowerCase() === segments[cut + i].toLowerCase())) return '';
  const root = segments.slice(0, cut).join('\\');
  return root.endsWith(':') ? `${root}\\` : root;
}

export function planCompile(written: string, result: string, pex: string, output: string) {
  const parts = /^ScriptName[ \t]+(\S+)/im.exec(result)?.[1].split(':') ?? [];
  const typed = output.trim().replace(/^"|"$/g, '');
  const namespaceRoot = typed ? '' : rootAbove(parentFolder(written), parts.slice(0, -1));
  const folder = (typed || namespaceRoot || parentFolder(written)).replace(/[\\/]+$/, '');
  const name = parts.length ? `${parts[parts.length - 1]}.pex` : '';
  const decompiled = baseName(pex);
  // Only a different file name proves two paths differ: links, short names and mapped drives hide the same folder.
  const mayReplace = !name || /~\d/.test(decompiled) || decompiled.toLowerCase() === name.toLowerCase();
  const target = name ? [folder, ...parts.slice(0, -1), name].join('\\') : `a .pex under ${folder}`;
  return { namespaceRoot, target, mayReplace };
}

export function baseName(p: string): string {
  return p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;
}
