import type { WorldPropertiesResult, WorldPropertyChanges } from '../../../core/backend';
import { useFo4SchemaVersion } from '../../../core/fo4Schema';
import CellWorldPanel from './CellWorldPanel';
import WorldFlagGroup from './WorldFlagGroup';
import { splitWorldSections } from './worldspaceFlags';

export default function WorldspaceForm({ properties, onEdit }: {
  properties: WorldPropertiesResult;
  onEdit: (changes: WorldPropertyChanges) => Promise<string | null>;
}) {
  useFo4SchemaVersion();
  const sections = splitWorldSections(properties.descriptors).map(item => ({
    ...item,
    properties: { ...properties, descriptors: item.descriptors },
  }));
  const flagValue = (name: string): number | null => {
    const value = properties.values[name];
    return typeof value === 'number' ? value : null;
  };

  return (
    <div className="world-form">
      {sections.map(({ section, properties: sectionProperties, descriptors }) => (
        <div key={section.title} className="world-form-section">
          {descriptors.length > 0 && (
            <CellWorldPanel properties={sectionProperties} onEdit={onEdit} heading={section.title} />
          )}
          {section.flags && properties.descriptors.some(d => d.name === section.flags?.name) && (
            <>
              {descriptors.length === 0 && <div className="cell-layers-head"><span>{section.title}</span></div>}
              <WorldFlagGroup
                key={properties.formKey}
                name={section.flags.name}
                label={section.flags.label}
                bits={section.flags.bits}
                value={flagValue(section.flags.name)}
                readOnly={properties.descriptors.some(d => d.name === section.flags?.name && d.readOnly)}
                onEdit={onEdit}
              />
            </>
          )}
        </div>
      ))}
    </div>
  );
}
