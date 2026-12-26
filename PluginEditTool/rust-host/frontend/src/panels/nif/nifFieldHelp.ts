const FIELD_HELP: Record<string, string> = {
  name: "This block's name. Blocks reference each other by index, so renaming is safe unless a connect point names this node as its parent; the save is refused in that case.",
  translation: 'Position offset from the parent block, in game units (X, Y, Z). NIF space is Z-up.',
  scale: 'Uniform size multiplier for this block and its children. 1 = original size.',
  verts: 'Number of vertices in this mesh (read-only).',
  tris: 'Number of triangles in this mesh (read-only).',
  shaderType: 'The shader block driving how this mesh is lit and textured (read-only).',
  material: 'Optional path to a .bgsm material file (relative to Data\\) that overrides the shader settings below. Leave blank to use the in-NIF values.',
  emissiveColor: 'Self-illumination (glow) color of the surface. Black = no glow.',
  emissiveMultiple: 'Strength multiplier for the emissive glow color.',
  specularColor: 'Color of the shiny specular highlights.',
  specularStrength: 'Intensity of the specular highlights (0 = matte).',
  glossiness: 'Tightness of the specular highlight -- higher looks smoother/shinier with a smaller hotspot.',
  alpha: 'Overall surface opacity from the shader (1 = fully opaque). For see-through transparency you usually also enable Alpha Blend below.',
  uvOffset: 'Shifts the texture across the surface (U, V). Use to pan/align a texture.',
  uvScale: 'Tiles/scales the texture (U, V). Values above 1 repeat the texture.',
  shaderFlags: 'Rendering feature toggles for the shader. Only the commonly-edited flags are shown; any others already in the file are left untouched.',
  alphaBlend: 'Smooth transparency using the diffuse texture’s alpha channel (for glass, foliage edges, decals).',
  alphaTest: 'Hard cutout transparency -- pixels are either fully shown or fully hidden using the Threshold below (for chain-link, leaves).',
  alphaThreshold: 'Cutoff value (0-255) for Alpha Test: pixels with alpha below this are discarded.',

  eff_baseColor: 'Base tint color of the effect shader.',
  eff_baseColorScale: 'Brightness multiplier for the base color.',
  eff_emittanceColor: 'Emissive glow color of the effect.',
  eff_envMapScale: 'Strength of environment (cubemap) reflection.',
  eff_falloffStartOpacity: 'Opacity where the view-angle edge fade begins.',
  eff_falloffStopOpacity: 'Opacity where the view-angle edge fade ends.',
  eff_softFalloffDepth: 'Distance over which the effect softly fades where it meets other geometry.',
  eff_sourceTexture: 'Main texture for the effect (relative to Data\\).',
  eff_greyscaleTexture: 'Greyscale-to-palette lookup texture for the effect.',
  eff_normalTexture: 'Normal/bump map for the effect.',

  layer: 'Havok collision layer. 1 = static world geometry. Controls what this collides with.',
  boxDimensions: 'Half-extents of the collision box in Havok units (roughly game units × 0.0143).',
  boxRadius: 'Rounding/convex radius applied to the collision box edges.',
};
const TEX_HELP: Record<string, string> = {
  tex0: 'Diffuse / base color map (usually _d.dds).',
  tex1: 'Normal / bump map (usually _n.dds).',
  tex2: 'Specular, glow, or subsurface map depending on the shader.',
  tex3: 'Greyscale-to-palette or detail map.',
  tex4: 'Environment cubemap for reflections.',
  tex5: 'Environment/specular mask.',
  tex6: 'Tint or subsurface-scattering map.',
  tex7: 'Smoothness / specular map.',
  tex8: 'PBR lighting (_l) map, read by Fallout 4 Fusion Shaders (F4FS).',
  tex9: 'PBR reflectance (_r) map, read by Fallout 4 Fusion Shaders (F4FS).',
};

export const fieldHelp = (key: string, type: string): string => {
  if (key in TEX_HELP) return TEX_HELP[key];
  if (key === 'material' && type === 'int') return 'Havok material index -- sets the impact/footstep sound and friction of the collision.';
  return FIELD_HELP[key] ?? '';
};
