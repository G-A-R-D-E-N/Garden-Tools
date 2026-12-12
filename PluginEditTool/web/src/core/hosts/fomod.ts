export type FomodExtraAttribute = { name: string; value: string };

export type FomodExtras = { extraAttributes?: FomodExtraAttribute[]; extraXml?: string[] };

export type FomodDependencyKind = 'file' | 'flag' | 'game' | 'fomm' | 'group';

export type FomodDependency = FomodExtras & {
  kind: FomodDependencyKind;
  name: string;
  value: string;
  op: string;
  children: FomodDependency[];
};

export type FomodFileItem = FomodExtras & {
  folder: boolean;
  source: string;
  destination: string;
  hasDestination: boolean;
  alwaysInstall: boolean;
  installIfUsable: boolean;
  priority: number;
};

export type FomodFlag = { name: string; value: string };

export type FomodTypePattern = { when: FomodDependency; type: string };

export type FomodTypeDescriptor = {
  dynamic: boolean;
  type: string;
  defaultType: string;
  patterns: FomodTypePattern[];
};

export type FomodPlugin = FomodExtras & {
  name: string;
  description: string;
  image: string;
  files: FomodFileItem[];
  flags: FomodFlag[];
  typeDescriptor: FomodTypeDescriptor;
};

export type FomodGroup = FomodExtras & { name: string; type: string; order: string; plugins: FomodPlugin[] };

export type FomodStep = FomodExtras & {
  name: string;
  visible: FomodDependency | null;
  order: string;
  groups: FomodGroup[];
};

export type FomodConditionalInstall = { when: FomodDependency; files: FomodFileItem[] };

export type FomodModuleImage = { path: string; showImage: string; showFade: string; height: string };

export type FomodModuleConfig = FomodExtras & {
  moduleName: string;
  namePosition: string;
  nameColour: string;
  moduleImage: FomodModuleImage | null;
  moduleDependencies: FomodDependency | null;
  requiredFiles: FomodFileItem[];
  stepOrder: string;
  steps: FomodStep[];
  conditionalInstalls: FomodConditionalInstall[];
};

export type FomodInfo = FomodExtras & {
  name: string;
  author: string;
  version: string;
  website: string;
  description: string;
  groups: string[];
};

export type FomodDocument = {
  info: FomodInfo | null;
  module: FomodModuleConfig | null;
  infoEncoding: 'utf-8' | 'utf-16';
  moduleEncoding: 'utf-8' | 'utf-16';
};

export type FomodFinding = { severity: 'error' | 'warning' | string; code: string; path: string; message: string };

export type FomodCounts = { errors: number; warnings: number };

export type FomodReadResult = {
  folder: string;
  infoPath: string;
  modulePath: string;
  infoExists: boolean;
  moduleExists: boolean;
  document: FomodDocument;
  errors: string[];
  notes: string[];
};

export type FomodValidateResult = { findings: FomodFinding[]; counts: FomodCounts; errors: string[] };

export type FomodWriteResult = {
  dryRun: boolean;
  written: string[];
  backups: string[];
  findings: FomodFinding[];
  counts: FomodCounts;
  infoXml?: string;
  moduleXml?: string;
};

export type FomodDirectoryEntry = { name: string; isDirectory: boolean; size: number };

export type FomodDirectoryListing = { relative: string; entries: FomodDirectoryEntry[]; truncated: boolean };

export type FomodImage = { mime: string; dataUri: string };

export interface FomodHost {
  BrowseForFolder(title: string): Promise<string>;
  Read(modFolder: string): Promise<FomodReadResult>;
  Validate(modFolder: string, document: FomodDocument | null): Promise<FomodValidateResult>;
  Write(modFolder: string, document: FomodDocument, dryRun: boolean): Promise<FomodWriteResult>;
  ListDirectory(modFolder: string, relative: string): Promise<FomodDirectoryListing>;
  ReadImage(modFolder: string, relative: string): Promise<FomodImage>;
}
