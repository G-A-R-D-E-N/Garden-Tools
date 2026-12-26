type Notes = { warnings?: string[] };

export type HazardsReply = Notes & {
  plugin: string;
  rows: { code: string; formKey: string; editorId: string; message: string; basis?: string }[];
};

export type ExplainReply = Notes & {
  record: { formKey: string; signature: string; editorId: string; plugin: string };
  rows: {
    kind: 'reference' | 'script' | 'asset';
    depth: number;
    from?: string;
    status: string;
    via?: string;
    formKey?: string;
    signature?: string;
    editorId?: string;
    name?: string;
    path?: string;
  }[];
  truncated: boolean;
};

export type QuestStatusReply = Notes & {
  plugin: string;
  rows: {
    formKey: string;
    editorId: string;
    start: string;
    seq: string;
    issues: string[];
    details: string[];
    emptyFunctions?: string[];
  }[];
};

const MAX_LINES = 40;
const MAX_EXPLAIN_LINES = 200;

function joined(head: string, lines: string[], { warnings = [] }: Notes, max = MAX_LINES): string {
  const hidden = lines.length - max;
  return [
    head,
    ...lines.slice(0, max),
    ...(hidden > 0 ? [`...and ${hidden} more line(s)`] : []),
    ...warnings.map(warning => `Warning: ${warning}`),
  ].join('\n');
}

export function hazardReport(reply: HazardsReply): string {
  const { plugin, rows } = reply;
  const head = rows.length === 0 ? `No runtime hazards found in ${plugin}.` : `${rows.length} runtime hazard(s) in ${plugin}:`;
  return joined(
    head,
    rows.map(r => `${r.code} ${r.formKey} (${r.editorId}): ${r.message}${r.basis ? ` [${r.basis}]` : ''}`),
    reply,
  );
}

export function explainReport(reply: ExplainReply): string {
  const { record, rows, truncated } = reply;
  const lines = rows.map(row => {
    const target = row.kind === 'reference'
      ? `${row.via} -> ${[row.formKey, row.signature, row.editorId].filter(Boolean).join(' ')}`
      : `${row.kind} ${row.kind === 'script' ? row.name : row.path}`;
    const origin = row.depth > 1 && row.from ? `[from ${row.from}] ` : '';
    return `${'  '.repeat(row.depth)}${origin}${target}: ${row.status}`;
  });
  if (truncated) lines.unshift('The list was cut off.');
  const head = `${record.formKey} ${record.signature} ${record.editorId} [${record.plugin}]`;
  return joined(head, lines, reply, MAX_EXPLAIN_LINES);
}

export function questStatusReport(reply: QuestStatusReply): string {
  const { plugin, rows } = reply;
  const flagged = rows.filter(row => row.issues.length > 0);
  const clean = rows.filter(row => row.issues.length === 0);
  const listed = [...flagged, ...clean];
  const lines = listed.flatMap(row => [
    `${row.formKey} (${row.editorId}): start ${row.start}, seq ${row.seq}`,
    ...row.issues.map((code, i) => `  ${code}: ${row.details[i] ?? ''}`),
    ...(row.emptyFunctions ?? []).map(name => `  empty function: ${name}`),
  ]);
  return joined(`${rows.length} quest(s) checked in ${plugin}, ${flagged.length} with issues.`, lines, reply);
}
