declare module '../../../core/hosts/hkx' {
  interface HkxHost {
    Subgraph?(pluginPath: string, formId: string, dataFolder?: string | null): Promise<string>;
  }
}

export {};
