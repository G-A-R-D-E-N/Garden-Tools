using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum NpcVisualSource : byte { FaceGen = 0, Skin = 1, Outfit = 2, ObjectTemplate = 3 }

public sealed record NpcVisualPart(string MeshEntry, uint BipedSlots, NpcVisualSource Source);

public sealed record NpcVisual(FormKey Npc, FormKey? Race, string? RaceEditorId, bool Female, float[]? SkinTint,
    string? SkeletonHkxEntry, IReadOnlyList<NpcVisualPart> Parts, string? IdleClipEntry, IReadOnlyList<string> Stubs,
    bool SeedDependent = false);

public sealed record PowerArmorRaceInfoRecord(FormKey Race, bool IsPowerArmorRace, bool HasFusionCoreSlot,
    uint RaceFlags, uint KeywordCount);

public sealed record PowerArmorPieceInfoRecord(FormKey Armor, bool IsPowerArmor, bool IsFrame, PowerArmorSlot Slot,
    uint BipedFlags, uint Health, uint ArmorRating, uint Value, float Weight, FormKey? Race, uint KeywordCount);

public sealed record ArmorAddons(IReadOnlyList<NpcVisualPart> Parts, uint MatchedSlots, IReadOnlyList<string> Stubs);

public sealed record ArmorBipedSlots(bool HasBod2, uint FirstPersonFlags, uint? ArmorType);

public sealed record ColorForm(
    FormKey FormKey,
    string EditorId,
    uint Flags,
    uint RawColor,
    byte[] Rgba,
    float RemappingIndex)
{
    public bool IsPlayable => (Flags & 0x1u) != 0;
    public bool IsRemappingIndex => (Flags & 0x2u) != 0;
    public bool IsExtendedLut => (Flags & 0x4u) != 0;
}

public sealed record HeadPartTri(uint PartType, string MeshEntry);

public sealed record HeadPart(
    FormKey FormKey,
    string EditorId,
    string ModelEntry,
    byte Flags,
    uint PartType,
    FormKey? TextureSet,
    FormKey? MaterialSwap,
    FormKey? Color,
    FormKey? ValidRaces,
    IReadOnlyList<FormKey> ExtraParts,
    IReadOnlyList<HeadPartTri> TriParts);

public sealed record RaceTintTemplateColor(
    FormKey? ColorForm,
    byte[] Rgba,
    uint ColorFlags,
    float RemappingIndex,
    float Alpha,
    ushort TemplateIndex,
    uint BlendOp);

public sealed record RaceTintLayer(
    ushort Slot,
    ushort Index,
    ushort Flags,
    uint BlendOp,
    float DefaultValue,
    uint CategoryIndex,
    bool Female,
    string GroupName,
    uint GroupNameStringId,
    IReadOnlyList<string> MaskTextures,
    IReadOnlyList<RaceTintTemplateColor> TemplateColors);

public sealed record RaceMorphPreset(
    uint Index,
    string Name,
    uint NameStringId,
    string MorphName,
    FormKey? TextureSet,
    bool Playable);

public sealed record RaceMorphGroup(
    string Name,
    ushort MaskIndex,
    bool Female,
    IReadOnlyList<RaceMorphPreset> Presets,
    IReadOnlyList<uint> SliderIndices);

public sealed record RaceMorphSlider(uint Id, string MinMorphName, string MaxMorphName, bool Female);

public sealed record RaceFaceMorphRegion(uint Index, string Name, uint NameStringId, bool Female);

public sealed record RaceFaceGen(
    FormKey Race,
    string? RaceEditorId,
    bool Female,
    ColorForm? DefaultHairColor,
    IReadOnlyList<RaceTintLayer> TintLayers,
    IReadOnlyList<RaceMorphGroup> MorphGroups,
    IReadOnlyList<RaceMorphSlider> MorphSliders,
    IReadOnlyList<RaceFaceMorphRegion> FaceMorphRegions,
    IReadOnlyList<HeadPart> DefaultHeadParts,
    IReadOnlyList<string> Stubs);

public sealed record NpcTintLayer(
    ushort DataType,
    ushort Index,
    byte Value,
    byte[]? Color,
    short? TemplateColorIndex,
    bool ResolvedFromRace,
    ushort Slot,
    ushort Flags,
    uint BlendOp,
    string GroupName,
    uint GroupNameStringId,
    string MaskTexture);

public sealed record NpcFaceBoneMorph(
    uint RegionIndex,
    float[] Position,
    float[] Rotation,
    float Scale,
    string RegionName,
    uint RegionNameStringId);

public sealed record NpcMorphSliderWeight(
    uint Key,
    float Value,
    string TriMorphName,
    float TriWeight,
    string PresetName,
    uint PresetNameStringId);

public sealed record NpcFaceGen(
    FormKey Npc,
    FormKey? Race,
    string? RaceEditorId,
    bool Female,
    float[]? SkinTint,
    ColorForm? HairColor,
    ColorForm? FacialHairColor,
    float? FacialMorphIntensity,
    float[]? BodyMorphRegions,
    IReadOnlyList<HeadPart> HeadParts,
    IReadOnlyList<NpcTintLayer> TintLayers,
    IReadOnlyList<NpcFaceBoneMorph> FaceBoneMorphs,
    IReadOnlyList<NpcMorphSliderWeight> MorphSliders,
    IReadOnlyList<string> Stubs,
    bool SeedDependent = false);

public sealed unsafe partial class RadicleEnvironment
{
    [Obsolete("Tools only: pass the level the actor spawns at and a stable seed, or every placed reference draws level 1.")]
    public NpcVisual NpcVisual(Record npc) => NpcVisual(npc, null, 0);

    /// <param name="level">Must be the level the actor actually spawns at, 1..65535.</param>
    /// <param name="seed">Must be stable for one placed reference.</param>
    public NpcVisual NpcVisual(Record npc, ushort? level, ulong seed)
    {
        using var use = Use(npc);
        var options = new Native.NpcVisualOptions();
        options.HasLevel = (byte)(level.HasValue ? 1 : 0);
        options.Level = level ?? 0;
        options.Seed = seed;
        Native.NpcVisual* v;
        Call.Check(RadicleNative.NpcVisualDecodeEx(use.Pointer, npc.Handle, &options, &v));
        try
        {
            var parts = Call.Copy<Native.NpcVisualPart>(v->Parts, v->PartCount)
                .Select(p => new NpcVisualPart(Utf8.Read(p.MeshEntry)!, p.BipedSlots, (NpcVisualSource)p.Source)).ToArray();
            var stubs = Call.Copy<IntPtr>(v->Stubs, v->StubCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray();
            return new(FormKey.FromNative(v->Npc)!.Value, v->HasRace == 0 ? null : FormKey.FromNative(v->Race),
                Utf8.Read(v->RaceEditorId), v->Female != 0,
                v->HasSkinTint == 0 ? null : new[] { v->SkinTint[0], v->SkinTint[1], v->SkinTint[2], v->SkinTint[3] },
                Utf8.Read(v->SkeletonHkxEntry), parts, Utf8.Read(v->IdleClipEntry), stubs, v->SeedDependent != 0);
        }
        finally { RadicleNative.NpcVisualFree(v); }
    }

    public ArmorAddons ArmorAddons(Record armor, FormKey race, bool female, bool firstPerson)
    {
        using var use = Use(armor);
        using var strings = new NativeStrings();
        Native.ArmorAddons* a;
        Call.Check(RadicleNative.ArmorAddonsDecode(use.Pointer, armor.Handle, strings.Key(race),
            (byte)(female ? 1 : 0), (byte)(firstPerson ? 1 : 0), &a));
        try
        {
            var parts = Call.Copy<Native.NpcVisualPart>(a->Parts, a->PartCount)
                .Select(p => new NpcVisualPart(Utf8.Read(p.MeshEntry)!, p.BipedSlots, (NpcVisualSource)p.Source)).ToArray();
            var stubs = Call.Copy<IntPtr>(a->Stubs, a->StubCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray();
            return new(parts, a->MatchedSlots, stubs);
        }
        finally { RadicleNative.ArmorAddonsFree(a); }
    }

    public ArmorBipedSlots ArmorBipedSlots(Record armor)
    {
        using var use = Use(armor);
        Native.ArmorBipedSlots slots;
        Call.Check(RadicleNative.ArmorBipedSlotsDecode(use.Pointer, armor.Handle, &slots));
        return new(slots.HasBod2 != 0, slots.FirstPersonFlags, slots.HasArmorType != 0 ? slots.ArmorType : (uint?)null);
    }

    // Constraint: null when the CLFM has no CNAM; Rgba is zero for a remapping-index color.
    public ColorForm? ColorForm(Record color)
    {
        using var use = Use(color);
        Native.ColorFormInfo* info;
        if (!Call.Found(RadicleNative.ColorFormDecode(use.Pointer, color.Handle, &info))) return null;
        try { return CopyColorForm(info->Color); }
        finally { RadicleNative.ColorFormFree(info); }
    }

    public RaceFaceGen RaceFaceGen(Record race, bool female)
    {
        using var use = Use(race);
        Native.RaceFacegen* r;
        Call.Check(RadicleNative.RaceFacegenDecode(use.Pointer, race.Handle, (byte)(female ? 1 : 0), &r));
        try
        {
            var tintLayers = Call.Copy<Native.RaceTintLayer>(r->TintLayers, r->TintLayerCount).Select(t =>
            {
                var masks = Call.Copy<IntPtr>(t.MaskTextures, t.MaskTextureCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray();
                var colors = Call.Copy<Native.RaceTintTemplateColor>(t.TemplateColors, t.TemplateColorCount)
                    .Select(tc => new RaceTintTemplateColor(
                        tc.HasColorForm == 0 ? null : FormKey.FromNative(tc.ColorForm),
                        new[] { tc.Rgba[0], tc.Rgba[1], tc.Rgba[2], tc.Rgba[3] },
                        tc.ColorFlags, tc.RemappingIndex, tc.Alpha, tc.TemplateIndex, tc.BlendOp)).ToArray();
                return new RaceTintLayer(
                    t.Slot, t.Index, t.Flags, t.BlendOp, t.DefaultValue, t.CategoryIndex, t.Female != 0,
                    Utf8.Read(t.GroupName) ?? string.Empty, t.GroupNameStringId, masks, colors);
            }).ToArray();

            var morphGroups = Call.Copy<Native.RaceMorphGroup>(r->MorphGroups, r->MorphGroupCount).Select(g =>
            {
                var presets = Call.Copy<Native.RaceMorphPreset>(g.Presets, g.PresetCount)
                    .Select(p => new RaceMorphPreset(
                        p.Index, Utf8.Read(p.Name) ?? string.Empty, p.NameStringId,
                        Utf8.Read(p.MorphName) ?? string.Empty,
                        p.HasTextureSet == 0 ? null : FormKey.FromNative(p.TextureSet),
                        p.Playable != 0)).ToArray();
                var sliders = Call.Copy<uint>(g.SliderIndices, g.SliderIndexCount);
                return new RaceMorphGroup(Utf8.Read(g.Name) ?? string.Empty, g.MaskIndex, g.Female != 0, presets, sliders);
            }).ToArray();

            var morphSliders = Call.Copy<Native.RaceMorphSlider>(r->MorphSliders, r->MorphSliderCount)
                .Select(s => new RaceMorphSlider(
                    s.Id, Utf8.Read(s.MinMorphName) ?? string.Empty, Utf8.Read(s.MaxMorphName) ?? string.Empty, s.Female != 0)).ToArray();

            var faceRegions = Call.Copy<Native.RaceFaceMorphRegion>(r->FaceMorphRegions, r->FaceMorphRegionCount)
                .Select(f => new RaceFaceMorphRegion(f.Index, Utf8.Read(f.Name) ?? string.Empty, f.NameStringId, f.Female != 0)).ToArray();

            var headParts = Call.Copy<Native.HeadPart>(r->DefaultHeadParts, r->DefaultHeadPartCount)
                .Select(CopyHeadPart).ToArray();
            var stubs = Call.Copy<IntPtr>(r->Stubs, r->StubCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray();

            return new RaceFaceGen(
                FormKey.FromNative(r->Race)!.Value,
                Utf8.Read(r->RaceEditorId),
                r->Female != 0,
                r->HasDefaultHairColor == 0 ? null : CopyColorForm(r->DefaultHairColor),
                tintLayers, morphGroups, morphSliders, faceRegions, headParts, stubs);
        }
        finally { RadicleNative.RaceFacegenFree(r); }
    }

    public NpcFaceGen NpcFaceGen(Record npc, ushort? level = null, ulong seed = 0)
    {
        using var use = Use(npc);
        var options = new Native.NpcVisualOptions
        {
            HasLevel = (byte)(level.HasValue ? 1 : 0),
            Level = level ?? 0,
            Seed = seed,
        };
        Native.NpcFacegen* f;
        Call.Check(RadicleNative.NpcFacegenDecodeEx(use.Pointer, npc.Handle, &options, &f));
        try
        {
            var headParts = Call.Copy<Native.HeadPart>(f->HeadParts, f->HeadPartCount).Select(CopyHeadPart).ToArray();
            var tintLayers = Call.Copy<Native.NpcTintLayer>(f->TintLayers, f->TintLayerCount)
                .Select(t => new NpcTintLayer(
                    t.DataType, t.Index, t.Value,
                    t.HasColor == 0 ? null : new[] { t.Color[0], t.Color[1], t.Color[2], t.Color[3] },
                    t.HasTemplateColorIndex == 0 ? null : t.TemplateColorIndex,
                    t.ResolvedFromRace != 0, t.Slot, t.Flags, t.BlendOp,
                    Utf8.Read(t.GroupName) ?? string.Empty, t.GroupNameStringId,
                    Utf8.Read(t.MaskTexture) ?? string.Empty)).ToArray();
            var boneMorphs = Call.Copy<Native.NpcFaceBoneMorph>(f->FaceBoneMorphs, f->FaceBoneMorphCount)
                .Select(m => new NpcFaceBoneMorph(
                    m.RegionIndex,
                    new[] { m.Position[0], m.Position[1], m.Position[2] },
                    new[] { m.Rotation[0], m.Rotation[1], m.Rotation[2] },
                    m.Scale,
                    Utf8.Read(m.RegionName) ?? string.Empty,
                    m.RegionNameStringId)).ToArray();
            var sliders = Call.Copy<Native.NpcMorphSliderWeight>(f->MorphSliders, f->MorphSliderCount)
                .Select(s => new NpcMorphSliderWeight(
                    s.Key, s.Value, Utf8.Read(s.TriMorphName) ?? string.Empty, s.TriWeight,
                    Utf8.Read(s.PresetName) ?? string.Empty, s.PresetNameStringId)).ToArray();
            var stubs = Call.Copy<IntPtr>(f->Stubs, f->StubCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray();

            return new NpcFaceGen(
                FormKey.FromNative(f->Npc)!.Value,
                f->HasRace == 0 ? null : FormKey.FromNative(f->Race),
                Utf8.Read(f->RaceEditorId),
                f->Female != 0,
                f->HasSkinTint == 0 ? null : new[] { f->SkinTint[0], f->SkinTint[1], f->SkinTint[2], f->SkinTint[3] },
                f->HasHairColor == 0 ? null : CopyColorForm(f->HairColor),
                f->HasFacialHairColor == 0 ? null : CopyColorForm(f->FacialHairColor),
                f->HasFacialMorphIntensity == 0 ? null : f->FacialMorphIntensity,
                f->HasBodyMorphRegions == 0 ? null : new[] { f->BodyMorphRegions[0], f->BodyMorphRegions[1], f->BodyMorphRegions[2], f->BodyMorphRegions[3], f->BodyMorphRegions[4] },
                headParts, tintLayers, boneMorphs, sliders, stubs, f->SeedDependent != 0);
        }
        finally { RadicleNative.NpcFacegenFree(f); }
    }

    public PowerArmorRaceInfoRecord PowerArmorRaceInfo(Record record)
    {
        using var use = Use(record);
        Native.PowerArmorRaceInfo info;
        Call.Check(RadicleNative.PowerArmorRaceDecode(use.Pointer, record.Handle, &info));
        return new(FormKey.Required(info.Race, "power armor race"), info.IsPowerArmorRace != 0,
            info.HasFusionCoreSlot != 0, info.RaceFlags, info.KeywordCount);
    }

    public PowerArmorPieceInfoRecord PowerArmorPieceInfo(Record record)
    {
        using var use = Use(record);
        Native.PowerArmorPieceInfo info;
        Call.Check(RadicleNative.PowerArmorPieceDecode(use.Pointer, record.Handle, &info));
        return new(FormKey.Required(info.Armor, "power armor piece armor"), info.IsPowerArmor != 0, info.IsFrame != 0,
            info.Slot, info.BipedFlags, info.Health, info.ArmorRating, info.Value, info.Weight,
            info.HasRace == 0 ? null : FormKey.FromNative(info.Race), info.KeywordCount);
    }

    private static ColorForm CopyColorForm(Native.ColorForm c) =>
        new(FormKey.FromNative(c.FormKey)!.Value,
            Utf8.Read(c.EditorId) ?? string.Empty,
            c.Flags,
            c.RawColor,
            new[] { c.Rgba[0], c.Rgba[1], c.Rgba[2], c.Rgba[3] },
            c.RemappingIndex);

    private static HeadPart CopyHeadPart(Native.HeadPart h)
    {
        var extras = Call.Copy<Native.FormKey>(h.ExtraParts, h.ExtraPartCount)
            .Select(k => FormKey.FromNative(k)!.Value).ToArray();
        var tris = Call.Copy<Native.HeadPartTri>(h.TriParts, h.TriPartCount)
            .Select(t => new HeadPartTri(t.PartType, Utf8.Read(t.MeshEntry) ?? string.Empty)).ToArray();
        return new HeadPart(
            FormKey.FromNative(h.FormKey)!.Value,
            Utf8.Read(h.EditorId) ?? string.Empty,
            Utf8.Read(h.ModelEntry) ?? string.Empty,
            h.Flags,
            h.PartType,
            h.HasTextureSet == 0 ? null : FormKey.FromNative(h.TextureSet),
            h.HasMaterialSwap == 0 ? null : FormKey.FromNative(h.MaterialSwap),
            h.HasColor == 0 ? null : FormKey.FromNative(h.Color),
            h.HasValidRaces == 0 ? null : FormKey.FromNative(h.ValidRaces),
            extras,
            tris);
    }
}
