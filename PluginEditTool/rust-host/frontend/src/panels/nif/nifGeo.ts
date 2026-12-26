import type { ShapeSkin } from '../../util/skinPose';

export interface ShapeMaterialData {
  diffuse: string;
  normal: string;
  smoothSpec: string;
  glow: string;
  rootMaterialPath?: string;
  alphaBlend: boolean;
  alphaTest: boolean;
  alphaTestRef: number;
  alpha: number;
  twoSided: boolean;
  decal?: boolean;
  emitEnabled: boolean;
  emittanceColor: [number, number, number];
  emittanceMult: number;
  smoothness: number;
  pbr?: boolean;
  tileU?: boolean;
  tileV?: boolean;
  format?: string;
}

export interface NifTexRef { slot: number; path: string; }

export interface NifShapeGeo {
  name: string;
  block?: number;
  verts: number[];
  tris: number[];
  normals: number[];
  uvs: number[];
  uvs2?: number[];
  textures?: NifTexRef[];
  skinned?: boolean;
  skin?: ShapeSkin;
  billboard?: boolean;
  billboardMode?: number;
  world?: number[];
  effectShader?: boolean;
  textureClamp?: number;
  shaderType?: string;
  bgsmPath?: string;
  material?: ShapeMaterialData;
  effect?: NifEffectParams;
  vertexColors?: number[];
}

export interface NifEffectParams {
  baseColor: [number, number, number, number];
  baseColorScale: number;
  emissiveColor: [number, number, number];
  emissiveMultiple: number;
  useFalloff: boolean;
  falloffStartAngle: number; falloffStopAngle: number;
  falloffStartOpacity: number; falloffStopOpacity: number;
  softFalloffDepth: number;
  softEffect?: boolean; paletteColor?: boolean; paletteAlpha?: boolean;
  vertexAlpha: boolean;
  alphaBlend: boolean;
  alphaSrcBlend?: number;
  alphaDstBlend?: number;
  twoSided?: boolean;
}
export interface NifGeo { fo4: boolean; shapes: NifShapeGeo[]; source?: string; editorOnly?: boolean; markerShapes?: NifShapeGeo[]; }
export interface NifConnectMarker { world: number[]; active: boolean; }
