import {
  describeRepack,
  type HkxChannelReport, type HkxObjectDetail, type HkxObjectLink, type HkxObjectTree, type HkxPackfileReport,
  type HkxRepackReport, type HkxSearchReport, type HkxUsageReport,
} from './hkxInspectClient';

export type InspectOutcome =
  | { mode: 'object'; value: HkxObjectDetail }
  | { mode: 'tree'; value: HkxObjectTree }
  | { mode: 'search'; value: HkxSearchReport }
  | { mode: 'packfile'; value: HkxPackfileReport }
  | { mode: 'repack'; value: HkxRepackReport }
  | { mode: 'channels'; value: HkxChannelReport }
  | { mode: 'usage'; value: HkxUsageReport };

const linkText = (link: HkxObjectLink) =>
  `${link.member || 'offset ' + link.source_offset} -> `
  + (link.target_object >= 0 ? `object ${link.target_object} (${link.target_class})`
    : link.inner ? `inside its own span at ${link.target_offset}` : `section ${link.target_section} at ${link.target_offset}`);

function ObjectResult({ value }: { value: HkxObjectDetail }) {
  return (
    <>
      <div className="hkx-status">
        Object {value.object}: {value.class_name} at {value.offset}, signature {value.signature}
        {value.layout_known ? '' : ', no verified layout'}
      </div>
      <ul className="hkx-list" role="list" aria-label="Object fields">
        {value.fields.map(field => (
          <li key={`${field.offset}:${field.name}`}>
            {field.name} +{field.offset}: {field.value ? `${field.value} (${field.hex})` : field.hex}{field.reason ? ` (${field.reason})` : ''}
          </li>
        ))}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Incoming references">
        {value.incoming.map((link, at) => <li key={at}>from object {link.source_object}: {linkText(link)}</li>)}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Outgoing pointers">
        {value.outgoing.map((link, at) => <li key={at}>{linkText(link)}</li>)}
      </ul>
      {value.partial ? <div className="papyrus-warn" aria-label="Inspection note">{value.note}</div> : null}
    </>
  );
}

function TreeResult({ value }: { value: HkxObjectTree }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Object tree">
        {value.nodes.map(row => (
          <li key={row.node} style={{ paddingLeft: row.depth * 12 }}>
            {row.member ? `${row.member}: ` : ''}{row.class_name}{row.name ? ` "${row.name}"` : ''}
            {row.animation ? ` (${row.animation})` : ''}{row.summary ? ` ${row.summary}` : ''} #{row.object} @{row.offset}
            {row.repeated ? ' (shown above)' : ''}{row.cut ? ' (depth limit)' : ''}
          </li>
        ))}
      </ul>
      {value.partial ? <div className="papyrus-warn" aria-label="Inspection note">{value.note}</div> : null}
    </>
  );
}

function SearchResult({ value }: { value: HkxSearchReport }) {
  return (
    <ul className="hkx-list" role="list" aria-label="Search hits">
      {value.hits.map((hit, at) => (
        <li key={at}>[{hit.kind}] {hit.text} - {hit.file}{hit.object >= 0 ? ` #${hit.object}` : ''}</li>
      ))}
    </ul>
  );
}

function PackfileResult({ value }: { value: HkxPackfileReport }) {
  return (
    <>
      {(value.classes ?? []).length > 0 ? (
        <ul className="hkx-list" role="list" aria-label="Packfile classes">
          {(value.classes ?? []).map(row => (
            <li key={row.name + row.signature}>{row.name} x{row.count}: {row.layout_status.replace('_', ' ')}</li>
          ))}
        </ul>
      ) : null}
      {value.issues.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Packfile issues">
          {value.issues.map((line, at) => <li key={at}>{line}</li>)}
        </ul>
      ) : null}
    </>
  );
}

function ChannelsResult({ value }: { value: HkxChannelReport }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Channel audit">
        {value.files.map(file => (
          <li key={file.file}>
            {file.file}: {file.tracks} tracks, undriven offsets T{file.offset_translation} R{file.offset_rotation} S{file.offset_scale}
            {file.offsets.map(track => (
              <div key={track.track}>
                {track.bone_name}: {[track.translation_undriven && 'translation', track.rotation_undriven && 'rotation',
                  track.scale_undriven && 'scale'].filter(Boolean).join(', ')} not animated
              </div>
            ))}
          </li>
        ))}
      </ul>
      {value.skipped_files.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Skipped clips">
          {value.skipped_files.map(file => <li key={file.file}>{file.file}: {file.reason}</li>)}
        </ul>
      ) : null}
    </>
  );
}

function UsageResult({ value }: { value: HkxUsageReport }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Event usage">
        {value.events.map(event => (
          <li key={event.event_id}>
            {event.in_range ? event.name : `event ${event.event_id} (outside the table)`}: {event.sites.length === 0 ? 'no decoded site'
              : event.sites.map(site => `${site.site} ${site.owner}${site.member ? ` ${site.member}` : ''}`).join('; ')}
          </li>
        ))}
      </ul>
      <ul className="hkx-list" role="list" aria-label="State usage">
        {value.states.map(state => (
          <li key={state.state}>{state.name} (id {state.state_id}): {state.incoming} in, {state.outgoing} out{state.is_start ? ', start' : ''}</li>
        ))}
      </ul>
      {value.partial ? <div className="papyrus-warn" aria-label="Usage note">{value.note}</div> : null}
    </>
  );
}

export default function InspectResult({ result }: { result: InspectOutcome }) {
  switch (result.mode) {
    case 'object': return <ObjectResult value={result.value} />;
    case 'tree': return <TreeResult value={result.value} />;
    case 'search': return <SearchResult value={result.value} />;
    case 'packfile': return <PackfileResult value={result.value} />;
    case 'channels': return <ChannelsResult value={result.value} />;
    case 'usage': return <UsageResult value={result.value} />;
    case 'repack':
      return result.value.verdict !== 'equal' && result.value.verdict !== 'refused'
        ? <div className="papyrus-warn" role="note" aria-label="Repack check">{describeRepack(result.value)}</div>
        : null;
  }
}
