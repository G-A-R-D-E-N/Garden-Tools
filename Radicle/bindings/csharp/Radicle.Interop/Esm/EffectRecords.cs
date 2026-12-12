using System;
using System.Collections.Generic;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record EffectLinkEntry(string Name, FormKey? Key);

public sealed record EffectRecord(string Signature, string EditorId, IReadOnlyDictionary<string, double[]> Fields,
                                  IReadOnlyList<EffectLinkEntry> Links, IReadOnlyDictionary<string, string> Texts)
{
    public double Number(string name) => Fields[name][0];

    public FormKey? Link(string name)
    {
        foreach (var link in Links)
            if (link.Name == name) return link.Key;
        return null;
    }
}

public sealed record SpellDiseaseInfoRecord(FormKey Spell, uint BaseCost, uint SpitFlags, uint SpellType, uint CastType,
    uint TargetType, float ChargeTime, float CastDuration, float Range, uint EffectCount, bool IsDisease,
    bool IsAddiction, bool IsSustenanceEffect, bool IsAdrenaline);

public sealed record ConsumableSurvivalInfoRecord(FormKey Consumable, int Value, float Weight, uint EnitFlags,
    float AddictionChance, FormKey? Addiction, FormKey? UseSound, uint EffectCount, bool IsFood, bool IsDrink,
    bool IsMedicine, bool IsPoison, bool IsCaffeinated, bool IsDiseaseCure, bool IsHerbal);

public sealed unsafe partial class RadicleEnvironment
{
    public EffectRecord DecodeEffectRecord(Record record)
    {
        using var use = Use(record);
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.EffectRecordDecode(use.Pointer, record.Handle, &handle));
        try
        {
            EffectRecordInfo info;
            Call.Check(RadicleNative.EffectRecordInfoGet(handle, &info));
            var fields = new Dictionary<string, double[]>(checked((int)info.FieldCount));
            for (nuint i = 0; i < info.FieldCount; ++i)
            {
                EffectField field;
                Call.Check(RadicleNative.EffectRecordField(handle, i, &field));
                fields[Utf8.Read(field.Name)!] = field.Count == 0
                    ? Array.Empty<double>()
                    : new ReadOnlySpan<double>((void*)field.Values, checked((int)field.Count)).ToArray();
            }
            var links = new List<EffectLinkEntry>(checked((int)info.LinkCount));
            for (nuint i = 0; i < info.LinkCount; ++i)
            {
                EffectLink link;
                Call.Check(RadicleNative.EffectRecordLink(handle, i, &link));
                links.Add(new EffectLinkEntry(Utf8.Read(link.Name)!, FormKey.FromNative(link.Key)));
            }
            var texts = new Dictionary<string, string>(checked((int)info.TextCount));
            for (nuint i = 0; i < info.TextCount; ++i)
            {
                EffectText text;
                Call.Check(RadicleNative.EffectRecordText(handle, i, &text));
                texts[Utf8.Read(text.Name)!] = Utf8.Read(text.Value)!;
            }
            return new EffectRecord(Utf8.Read(info.Signature)!, Utf8.Read(info.EditorId)!, fields, links, texts);
        }
        finally
        {
            RadicleNative.EffectRecordFree(handle);
        }
    }

    public SpellDiseaseInfoRecord SpellDiseaseInfo(Record record)
    {
        using var use = Use(record);
        Native.SpellDiseaseInfo info;
        Call.Check(RadicleNative.SpellDiseaseInfoDecode(use.Pointer, record.Handle, &info));
        return new(FormKey.Required(info.Spell, "spell disease spell"), info.BaseCost, info.SpitFlags, info.SpellType,
            info.CastType, info.TargetType, info.ChargeTime, info.CastDuration, info.Range, info.EffectCount,
            info.IsDisease != 0, info.IsAddiction != 0, info.IsSustenanceEffect != 0, info.IsAdrenaline != 0);
    }

    public ConsumableSurvivalInfoRecord ConsumableSurvivalInfo(Record record)
    {
        using var use = Use(record);
        Native.ConsumableSurvivalInfo info;
        Call.Check(RadicleNative.ConsumableSurvivalInfoDecode(use.Pointer, record.Handle, &info));
        return new(FormKey.Required(info.Consumable, "consumable survival consumable"), info.Value, info.Weight,
            info.EnitFlags, info.AddictionChance,
            info.HasAddiction == 0 ? null : FormKey.FromNative(info.Addiction),
            info.HasUseSound == 0 ? null : FormKey.FromNative(info.UseSound), info.EffectCount, info.IsFood != 0,
            info.IsDrink != 0, info.IsMedicine != 0, info.IsPoison != 0, info.IsCaffeinated != 0,
            info.IsDiseaseCure != 0, info.IsHerbal != 0);
    }
}
