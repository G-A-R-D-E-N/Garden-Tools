export interface Creation {
  id: string;
  title: string;
  author: string;
  overview: string;
  description: string;
  price: string;
  platforms: string[];
  categories: string[];
  published: string;
  updated: string;
  version: string;
  url: string;
  imageUrl: string;
}

export interface CreationsPage {
  page: number;
  cached: boolean;
  hasMore: boolean;
  items: Creation[];
}

export type DraftKindId = 'discord' | 'reddit' | 'wiki';

export interface DraftTemplate {
  kind: DraftKindId;
  label: string;
  text: string;
  customized: boolean;
}

export interface DraftTemplates {
  placeholders: string[];
  templates: DraftTemplate[];
}

export interface RenderedDrafts {
  text: string;
  count: number;
  unknown: string[];
}

export interface SavedImages {
  folder: string;
  saved: number;
  skipped: number;
  failed: string[];
}

export interface CreationsHost {
  FetchListing(page: number): Promise<CreationsPage>;
  GetTemplates(): Promise<DraftTemplates>;
  SetTemplate(kind: DraftKindId, text: string): Promise<DraftTemplate>;
  RenderDrafts(kind: DraftKindId, template: string, items: Creation[]): Promise<RenderedDrafts>;
  BrowseForSave(kind: DraftKindId): Promise<string>;
  SaveDraft(path: string, text: string): Promise<{ path: string }>;
  GetCutoff(): Promise<string>;
  SetCutoff(date: string): Promise<string>;
  BrowseForImageFolder(): Promise<string>;
  SaveImages(folder: string, ids: string[]): Promise<SavedImages>;
}
