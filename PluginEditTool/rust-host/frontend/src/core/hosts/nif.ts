export type NifCollisionShape = 'none' | 'box' | 'hull' | 'mesh';

export type NifFbxUpAxis = 'file' | 'y' | 'z';

export interface NifConnectPoint {
  parent: string;
  name: string;
  rotation: number[];
  translation: number[];
  scale: number;
  world?: number[];
}

export interface NifConnectParentsBlock {
  block: number;
  type: 'BSConnectPoint::Parents';
  name: string;
  points: NifConnectPoint[];
}

export interface NifConnectChildrenBlock {
  block: number;
  type: 'BSConnectPoint::Children';
  name: string;
  skinned: boolean;
  names: string[];
}

export type NifConnectBlock = NifConnectParentsBlock | NifConnectChildrenBlock;

export interface NifHost {
  BrowseForFile(title: string, filter: string): Promise<string>;
  BrowseForFolder(title: string): Promise<string>;
  BrowseForSave(title: string, filter: string): Promise<string>;

  Import(objPath: string, outNif: string, material: string, texDiffuse: string,
         texNormal: string, collision: NifCollisionShape, fromBlender: boolean, massKg: number, overwrite: boolean): Promise<string>;
  ImportGltf(gltfPath: string, outNif: string, material: string, texDiffuse: string,
             texNormal: string, collision: NifCollisionShape, skeleton: string, overwrite: boolean): Promise<string>;
  ImportFbx(fbxPath: string, outNif: string, material: string, texDiffuse: string, texNormal: string,
            collision: NifCollisionShape, skeleton: string, overwrite: boolean, upAxis: NifFbxUpAxis, yawDegrees: number,
            dropToGround: boolean): Promise<string>;
  ExportFbx(nifPath: string, outFbx: string, overwrite: boolean): Promise<string>;
  TurnModel(nifPath: string, outNif: string, overwrite: boolean, yawDegrees: number, drawnYUp: boolean,
            dropToGround: boolean): Promise<string>;
  Inspect(nifPath: string): Promise<string>;
  Geo(nifPath: string): Promise<string>;
  ResolveAsset?(path: string, extract: boolean, limit: number): Promise<string>;
  LoadOrderReport?(fullLimit: number, lightLimit: number, ba2Limit: number, modelChecks?: number, textureChecks?: number): Promise<string>;
  LoadOrderReportProgress?(): Promise<string>;
  RecalculateObjectBounds?(plugin: string, formKeysJson: string, apply: boolean): Promise<string>;


  GetTexture(nifPath: string, relTexPath: string, textureRoot: string, reconstructZ?: boolean): Promise<string>;
  Verify(nifPath: string): Promise<string>;
  Fix(nifPath: string, outNif: string, check: string | null, overwrite: boolean): Promise<string>;
  ExportGltf(nifPath: string, outGlb: string, overwrite: boolean, materials: boolean, textures: string,
    tangents: boolean, vertexColours: boolean): Promise<string>;
  Tree(nifPath: string): Promise<string>;
  MaterialCompare(nifPath: string, shape: number, textureRoot: string): Promise<string>;
  MaterialTextureEdits(nifPath: string, shape: number, textureRoot: string): Promise<string>;
  MaterialShapes(nifPath: string, material: string): Promise<string>;
  Segments(nifPath: string, block: number): Promise<string>;

  ConnectPoints(nifPath: string): Promise<string>;
  ApplyConnectPoints(nifPath: string, opsJson: string, outNif: string, overwrite?: boolean, expectedSource?: string): Promise<string>;

  CollisionInfo(nifPath: string): Promise<string>;
  CollisionGeo(nifPath: string): Promise<string>;
  CollisionSet(nifPath: string, node: string, outNif: string, source: 'donor_nif' | 'kind',
               donorPath: string, kind: 'box' | 'hull' | 'mesh' | '', massKg: number, donorBody: number | undefined,
               overwrite: boolean, expectedSource: string, expectedDonorSource: string): Promise<string>;
  CollisionRemove(nifPath: string, node: string, outNif: string, overwrite: boolean, expectedSource: string): Promise<string>;

  UvGet(nifPath: string): Promise<string>;
  UvTransform(nifPath: string, block: number, channel: number, du: number, dv: number, sx: number, sy: number,
              rotationDegrees: number, outNif: string, overwrite?: boolean): Promise<string>;
  UvOp(op: string, argsJson: string): Promise<string>;
  VertexColorGet(nifPath: string): Promise<string>;
  VertexColorSet(nifPath: string, block: number, kind: string, channel: string | null, axis: string | null,
                 value: number | null, color: number[] | null, endColor: number[] | null, vertices: number[] | null,
                 outNif: string, expectedSource?: string): Promise<string>;

  ApplyEdits(nifPath: string, editsJson: string, outNif: string, expectedSource?: string, overwrite?: boolean): Promise<string>;
  CreateTextureSet(nifPath: string, block: number, textures: string[], outNif: string, expectedSource?: string): Promise<string>;
  CreateMeshScratch(): Promise<string>;
  DiscardMeshScratch(path: string): Promise<string>;
  ShapeOp(nifPath: string, outNif: string, op: string, blocksJson: string, creaseDegrees: number,
          overwrite: boolean, ratio: number, maxInfluences?: number, pruneThreshold?: number,
          sourceBlock?: number | null, tris?: number[] | null, distance?: number | null, loopA?: number[] | null,
          loopB?: number[] | null, normal?: number[] | null, offset?: number | null,
          edges?: [number, number][] | null, width?: number | null, expectedPath?: string, expectedSource?: string): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  StageDroppedFile(name: string, base64: string): Promise<string>;

  VehicleCut(nifPath: string, requestJson: string): Promise<string>;
  VehicleSelect(nifPath: string, requestJson: string): Promise<string>;
  VehicleFit(nifPath: string, requestJson: string): Promise<string>;
  VehicleFind(nifPath: string): Promise<string>;
  VehicleOpen(catalogPath: string, key: string): Promise<string>;
  VehicleSaveEntry(projectJson: string): Promise<string>;
  VehicleExport(nifPath: string, projectJson: string, outputFolder: string, chairPlugin: string, chairEditorId: string,
                overwrite: boolean): Promise<string>;
  VehicleExportFbx(nifPath: string, projectJson: string, outFbx: string, overwrite: boolean): Promise<string>;
  VehicleProjectSave(path: string, projectJson: string, overwrite: boolean): Promise<string>;
  VehicleProjectLoad(path: string): Promise<string>;
}
