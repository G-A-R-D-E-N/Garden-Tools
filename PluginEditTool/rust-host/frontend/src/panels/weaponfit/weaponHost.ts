declare module '../../core/hosts/nif' {
  interface NifHost {
    WeaponReport?(weapon: string, attachment: string, skeleton: string, animation: string, body: string,
                  request: string, baseClip: string, sources: string): Promise<string>;
    WeaponSave?(weapon: string, attachment: string, skeleton: string, animation: string, body: string,
                request: string, output: string, expectedSource: string, overwrite: boolean, baseClip: string,
                sources: string): Promise<string>;
    WeaponClips?(sources: string, plugin: string, weapon: string): Promise<string>;
    WeaponSheet?(weapon: string, attachment: string, request: string, output: string, overwrite: boolean): Promise<string>;
  }
}

export {};
