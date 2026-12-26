using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public readonly record struct ExteriorLayout(int CellX, int CellY, int BlockX, int BlockY, int SubblockX, int SubblockY);

public sealed record CellScolPart(string? ModelPath, IReadOnlyList<StaticPlacement> Placements);

public sealed record CellBaseObject(
    FormKey Key,
    string Signature,
    string? EditorId,
    string? TypeName,
    string? ModelPath,
    bool EditorMarker,
    bool HasDecal,
    string? DecalDiffuse,
    float? DecalWidth,
    float? DecalHeight,
    IReadOnlyList<CellScolPart> ScolParts);

public sealed record CellViewHeader(
    FormKey Key,
    string? EditorId,
    NameKind NameKind,
    string? NameText,
    uint NameStringId,
    bool Interior,
    (int X, int Y)? Grid,
    FormKey? Worldspace,
    int WinningPlugin,
    bool Localized);

public sealed record CellViewEntry(
    FormKey Key,
    string? RecordType,
    string? EditorId,
    FormKey? Base,
    CellBaseObject? BaseInfo,
    (float X, float Y, float Z) Position,
    (float X, float Y, float Z) Rotation,
    float Scale,
    bool Persistent,
    bool InitiallyDisabled,
    int WinningPlugin);

public sealed record CellViewData(CellViewHeader Header, IReadOnlyList<CellViewEntry> References);

public sealed record CellTerrainLayer(string Diffuse, float[] Weights);

public sealed record WorldCellTerrain(FormKey? Cell, int GridX, int GridY, float HeightBase, float[] Heights, byte[] Colors,
    IReadOnlyList<CellTerrainLayer> Layers);

public sealed record WorldTerrainData(IReadOnlyList<WorldCellTerrain> Cells, int MalformedCells);

public sealed record LandPaintLayerData(bool IsBase, FormKey? Texture, byte Quadrant, ushort Layer, float[] Alpha);

public sealed record LandPaintData(uint? Flags, byte[] Colors, IReadOnlyList<LandPaintLayerData> Layers);

public sealed record WorldspaceExtraData((int X, int Y)? MapUsable, (short X, short Y)? MapNorthWest, (short X, short Y)? MapSouthEast,
    (float Scale, float X, float Y, float Z)? MapOffset, float? LodMultiplier, (short X, short Y)? FixedCenter,
    FormKey? Music, FormKey? EncounterZone, FormKey? Location, string? MapImage);

public sealed unsafe partial class RadicleEnvironment
{
    // Constraint: the worldspace plugin must be loaded; a coordinate outside -110..110 is InvalidArgument and an absent cell is null.
    public Record? FindExteriorCell(FormKey worldspace, int x, int y)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr record;
        return Call.Found(RadicleNative.EnvFindExteriorCell(use.Pointer, strings.Key(worldspace), x, y, &record)) ? new Record(record, this) : null;
    }

    public Record? FindPersistentExteriorCell(FormKey worldspace)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr record;
        return Call.Found(RadicleNative.EnvFindPersistentExteriorCell(use.Pointer, strings.Key(worldspace), &record)) ? new Record(record, this) : null;
    }

    // Constraint: id is an editor ID or a "LOCALID:Plugin" key text; null means no cell matches.
    public FormKey? ResolveCell(string id)
    {
        ArgumentNullException.ThrowIfNull(id);
        using var use = Use();
        Native.FormKey key;
        return Call.Found(RadicleNative.EnvResolveCell(use.Pointer, id, &key)) ? FormKey.Required(key, "resolved cell") : null;
    }

    public FormKey? ResolveWorldspace(string id)
    {
        ArgumentNullException.ThrowIfNull(id);
        using var use = Use();
        Native.FormKey key;
        return Call.Found(RadicleNative.EnvResolveWorldspace(use.Pointer, id, &key)) ? FormKey.Required(key, "resolved worldspace") : null;
    }

    public FormKey? FindCellAtGrid(FormKey worldspace, int x, int y)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.FormKey key;
        return Call.Found(RadicleNative.EnvFindCellAtGrid(use.Pointer, strings.Key(worldspace), x, y, &key)) ? FormKey.Required(key, "cell at grid") : null;
    }

    // Constraint: a coordinate outside the exterior grid is InvalidArgument.
    public static ExteriorLayout ExteriorCellLayoutFor(int x, int y)
    {
        ExteriorCellLayout layout;
        Call.Check(RadicleNative.ExteriorCellLayoutFor(x, y, &layout));
        return new ExteriorLayout(layout.CellX, layout.CellY, layout.BlockX, layout.BlockY, layout.SubblockX, layout.SubblockY);
    }

    public static bool ExteriorCellCoordinateValid(int coordinate)
    {
        int valid;
        Call.Check(RadicleNative.ExteriorCellCoordinateValid(coordinate, &valid));
        return valid != 0;
    }

    // Invariant: the native view is copied into managed records and freed before return.
    public CellViewData CellView(FormKey cell)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr view;
        Call.Check(RadicleNative.EnvCellView(use.Pointer, s.Key(cell), &view));
        try
        {
            Native.CellSummary summary;
            Call.Check(RadicleNative.CellViewSummary(view, &summary));
            var references = new CellViewEntry[checked((int)RadicleNative.CellViewReferenceCount(view))];
            for (var i = 0; i < references.Length; ++i)
            {
                Native.CellReference reference;
                Call.Check(RadicleNative.CellViewReference(view, (nuint)i, &reference));
                CellBaseObject? baseInfo = null;
                if (reference.BaseInfo != IntPtr.Zero)
                {
                    var info = (Native.BaseObjectInfo*)reference.BaseInfo;
                    var parts = new CellScolPart[checked((int)info->ScolPartCount)];
                    for (var p = 0; p < parts.Length; ++p)
                    {
                        Native.ScolPart part;
                        Call.Check(RadicleNative.CellViewScolPart(view, (nuint)i, (nuint)p, &part));
                        parts[p] = ToScolPart(part);
                    }
                    baseInfo = ToBaseObject(info, parts);
                }
                references[i] = new CellViewEntry(
                    FormKey.Required(reference.Key, "cell reference"),
                    Utf8.Read(reference.RecordType),
                    Utf8.Read(reference.EditorId),
                    reference.HasBase != 0 ? FormKey.FromNative(reference.Base) : null,
                    baseInfo,
                    (reference.Position[0], reference.Position[1], reference.Position[2]),
                    (reference.Rotation[0], reference.Rotation[1], reference.Rotation[2]),
                    reference.Scale,
                    reference.Persistent != 0,
                    reference.InitiallyDisabled != 0,
                    checked((int)reference.WinningPlugin));
            }
            return new CellViewData(
                new CellViewHeader(
                    FormKey.Required(summary.Key, "cell"),
                    Utf8.Read(summary.EditorId),
                    summary.NameKind,
                    Utf8.Read(summary.NameText),
                    summary.NameStringId,
                    summary.Interior != 0,
                    summary.HasGrid != 0 ? (summary.GridX, summary.GridY) : null,
                    summary.HasWorldspace != 0 ? FormKey.FromNative(summary.Worldspace) : null,
                    checked((int)summary.WinningPlugin),
                    summary.Localized != 0),
                references);
        }
        finally { RadicleNative.CellViewFree(view); }
    }

    public CellBaseObject BaseObject(FormKey baseForm)
    {
        using var use = Use();
        using var s = new NativeStrings();
        Native.BaseObjectInfo* info;
        Call.Check(RadicleNative.EnvBaseObjectInfo(use.Pointer, s.Key(baseForm), &info));
        try
        {
            var parts = Call.Copy<Native.ScolPart>(info->ScolParts, info->ScolPartCount).Select(ToScolPart).ToArray();
            return ToBaseObject(info, parts);
        }
        finally { RadicleNative.BaseObjectInfoFree(info); }
    }

    public string ReferenceRelationsJson(FormKey reference)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvReferenceRelations(use.Pointer, strings.Key(reference), &json));
        return TakeJson(json);
    }

    public string RegionDecodeJson(Record record)
    {
        using var use = Use(record);
        IntPtr json;
        Call.Check(RadicleNative.RegionDecodeJson(use.Pointer, record.Handle, &json));
        return TakeJson(json);
    }

    public string WorldRegionsJson(FormKey worldspace)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvWorldRegionsJson(use.Pointer, strings.Key(worldspace), &json));
        return TakeJson(json);
    }

    public string CellSkyJson(FormKey cell)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvCellSkyJson(use.Pointer, strings.Key(cell), &json));
        return TakeJson(json);
    }

    public WorldTerrainData WorldTerrain(FormKey worldspace, int centerX, int centerY, int radius, int maxLayers = 0)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.WorldTerrain* terrain;
        Call.Check(RadicleNative.EnvWorldTerrain(use.Pointer, strings.Key(worldspace), centerX, centerY, radius, maxLayers, &terrain));
        try
        {
            var cells = Call.Copy<Native.CellTerrain>(terrain->Cells, terrain->CellCount).Select(c => new WorldCellTerrain(
                FormKey.FromNative(c.Cell), c.GridX, c.GridY, c.HeightBase,
                Call.Copy<float>(c.Heights, c.HeightCount), Call.Copy<byte>(c.Colors, c.ColorCount),
                Call.Copy<Native.TerrainLayer>(c.Layers, c.LayerCount)
                    .Select(l => new CellTerrainLayer(Utf8.Read(l.Diffuse) ?? string.Empty, Call.Copy<float>(l.Weights, l.WeightCount)))
                    .ToArray())).ToArray();
            return new WorldTerrainData(cells, checked((int)terrain->MalformedCells));
        }
        finally { RadicleNative.WorldTerrainFree(terrain); }
    }

    public LandPaintData LandscapePaint(Record record)
    {
        using var use = Use(record);
        LandPaint* paint;
        Call.Check(RadicleNative.LandscapePaint(use.Pointer, record.Handle, &paint));
        try
        {
            var layers = Call.Copy<Native.LandPaintLayer>(paint->Layers, paint->LayerCount)
                .Select(l => new LandPaintLayerData(l.IsBase != 0, FormKey.FromNative(l.Texture), l.Quadrant, l.Layer,
                    Call.Copy<float>(l.Alpha, l.AlphaCount)))
                .ToArray();
            return new LandPaintData(paint->HasFlags != 0 ? paint->Flags : null, Call.Copy<byte>(paint->Colors, paint->ColorCount), layers);
        }
        finally { RadicleNative.LandscapePaintFree(paint); }
    }

    public WorldspaceExtraData WorldspaceExtra(Record record)
    {
        using var use = Use(record);
        Native.WorldspaceExtra e;
        Call.Check(RadicleNative.WorldspaceGetExtra(use.Pointer, record.Handle, &e));
        return new WorldspaceExtraData(
            e.HasMapUsable != 0 ? (e.MapUsable[0], e.MapUsable[1]) : null,
            e.HasMapCells != 0 ? (e.MapNw[0], e.MapNw[1]) : null,
            e.HasMapCells != 0 ? (e.MapSe[0], e.MapSe[1]) : null,
            e.HasMapOffset != 0 ? (e.MapOffset[0], e.MapOffset[1], e.MapOffset[2], e.MapOffset[3]) : null,
            e.HasLodMultiplier != 0 ? e.LodMultiplier : null,
            e.HasFixedCenter != 0 ? (e.FixedCenter[0], e.FixedCenter[1]) : null,
            FormKey.FromNative(e.Music), FormKey.FromNative(e.EncounterZone), FormKey.FromNative(e.Location), Utf8.Read(e.MapImage));
    }

    // Constraint: a navmesh that is not a child of the cell is null.
    public bool? NavmeshPersistent(FormKey cell, FormKey navmesh)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        int persistent;
        return Call.Found(RadicleNative.EnvNavmeshPersistent(use.Pointer, strings.Key(cell), strings.Key(navmesh), &persistent))
            ? persistent != 0
            : null;
    }

    private static string TakeJson(IntPtr text)
    {
        try { return Utf8.Read(text) ?? string.Empty; }
        finally { if (text != IntPtr.Zero) RadicleNative.FreeText(text); }
    }

    private static CellScolPart ToScolPart(Native.ScolPart part) =>
        new(Utf8.Read(part.ModelPath),
            Call.Copy<Native.StaticPlacement>(part.Placements, part.PlacementCount)
                .Select(p => new StaticPlacement((p.Position[0], p.Position[1], p.Position[2]),
                                                 (p.Rotation[0], p.Rotation[1], p.Rotation[2]), p.Scale))
                .ToArray());

    private static CellBaseObject ToBaseObject(Native.BaseObjectInfo* info, CellScolPart[] parts) =>
        new(FormKey.Required(info->Key, "base object"),
            Encoding.Latin1.GetString(info->Signature, 4),
            Utf8.Read(info->EditorId),
            Utf8.Read(info->TypeName),
            Utf8.Read(info->ModelPath),
            info->EditorMarker != 0,
            info->HasDecal != 0,
            Utf8.Read(info->DecalDiffuse),
            info->HasDecalWidth != 0 ? info->DecalWidth : null,
            info->HasDecalHeight != 0 ? info->DecalHeight : null,
            parts);
}

public static unsafe class PluginFileCellEdits
{
    public static FormKey CreateInteriorCell(this PluginFile plugin, string editorId)
    {
        ArgumentNullException.ThrowIfNull(editorId);
        using var use = plugin.Use();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateInteriorCell(use.Pointer, editorId, &key));
        return FormKey.Required(key, "created interior cell");
    }

    // Constraint: flags bit 0 must stay clear and 0 selects the shipped exterior value 0x0002; the worldspace must already exist.
    public static FormKey CreateExteriorCell(this PluginFile plugin, FormKey worldspace, int x, int y,
                                             string? editorId = null, ushort flags = 0)
    {
        using var use = plugin.Use();
        using var strings = new NativeStrings();
        var creation = new Native.ExteriorCellCreation
        {
            Worldspace = strings.Key(worldspace), X = x, Y = y, EditorId = strings.Add(editorId), Flags = flags,
        };
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateExteriorCell(use.Pointer, &creation, &key));
        return FormKey.Required(key, "created exterior cell");
    }

    // Constraint: flags bit 0 must stay clear and is written verbatim, so 0 stays 0; the worldspace must exist and not have a persistent cell yet.
    public static FormKey CreateWorldspacePersistentCell(this PluginFile plugin, FormKey worldspace, ushort flags = 0)
    {
        using var use = plugin.Use();
        using var strings = new NativeStrings();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateWorldspacePersistentCell(use.Pointer, strings.Key(worldspace), flags, &key));
        return FormKey.Required(key, "created persistent cell");
    }

    // Constraint: signature is a placed reference type or LAND, localId 0 takes the next free id, and flags, position and subrecords stay with the caller.
    public static FormKey CreateRawCellChild(this PluginFile plugin, FormKey cell, string signature, bool persistent = false,
                                             uint localId = 0, ushort formVersion = 0)
    {
        ArgumentNullException.ThrowIfNull(signature);
        using var use = plugin.Use();
        using var strings = new NativeStrings();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateRawCellChild(use.Pointer, strings.Key(cell), signature, persistent ? 1 : 0, localId, formVersion, &key));
        return FormKey.Required(key, "created cell child");
    }
}

public sealed record CellPaste(FormKey Reference, Vector3 Position, Vector3 Rotation);

public sealed record PlaceOptions(bool Persistent = false, bool InitiallyDisabled = false, float? Scale = null,
                                  string? EditorId = null);

public readonly record struct LinkChange(FormKey? Target);

public sealed record PlacedBatchAction(FormKey? ReplaceBase = null, LinkChange? EnableParent = null,
                                       byte EnableParentFlags = 0, LinkChange? Layer = null, bool? Persistent = null);

public sealed record PlacedBatchResult(int Changed, IReadOnlyList<string> Skipped);

public sealed record CellDuplicate(FormKey Cell, int References, int NavmeshesSkipped);

public sealed record CreatedWorldspace(FormKey Worldspace, FormKey PersistentCell);

public sealed record CellGridMove(CellRelocateStatus Status, bool Relocated, int IncomingTeleportsUpdated,
                                  int NavmeshLinksUpdated);

public sealed record MultiboundAssignment(int Changed, string SkippedJson);

public sealed record CellAuditRemoval(int Duplicates, int Identical);

public sealed unsafe partial class PluginFile
{
    public IReadOnlyList<FormKey> PastePlacedReferences(RadicleEnvironment env, FormKey targetCell,
                                                        IReadOnlyList<CellPaste> items)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var native = new Native.PasteItem[items.Count];
        for (var i = 0; i < native.Length; ++i)
        {
            var item = new Native.PasteItem { Reference = s.Key(items[i].Reference) };
            WriteVector(item.Position, items[i].Position);
            WriteVector(item.Rotation, items[i].Rotation);
            native[i] = item;
        }
        PasteStatus status;
        nuint failed;
        Native.FormKey* keys;
        Call.Check(RadicleNative.PluginPastePlacedReferences(use.Pointer, envUse.Pointer, s.Key(targetCell),
                                                             (Native.PasteItem*)s.AddArray(native), (nuint)native.Length,
                                                             &status, &failed, &keys));
        try
        {
            return Call.Copy<Native.FormKey>((IntPtr)keys, (nuint)native.Length)
                .Select(key => FormKey.Required(key, "pasted reference")).ToArray();
        }
        finally { RadicleNative.FreeFormKeys(keys); }
    }

    public PlacedBatchResult ApplyPlacedBatch(RadicleEnvironment env, IReadOnlyList<FormKey> references,
                                              PlacedBatchAction action)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var keys = references.Select(key => s.Key(key)).ToArray();
        var native = new Native.BatchAction
        {
            HasReplaceBase = action.ReplaceBase is null ? 0 : 1,
            ReplaceBase = s.Key(action.ReplaceBase),
            HasEnableParent = action.EnableParent is null ? 0 : 1,
            EnableParent = s.Key(action.EnableParent?.Target),
            EnableParentFlags = action.EnableParentFlags,
            HasLayer = action.Layer is null ? 0 : 1,
            Layer = s.Key(action.Layer?.Target),
            HasPersistent = action.Persistent is null ? 0 : 1,
            Persistent = action.Persistent == true ? 1 : 0,
        };
        nuint changed, skippedCount;
        IntPtr* skipped;
        Call.Check(RadicleNative.PluginApplyPlacedBatch(use.Pointer, envUse.Pointer, (Native.FormKey*)s.AddArray(keys),
                                                        (nuint)keys.Length, &native, &changed, &skipped, &skippedCount));
        return new PlacedBatchResult(checked((int)changed), Call.TakeStrings(skipped, skippedCount));
    }

    public CellDuplicate DuplicateInteriorCell(RadicleEnvironment env, FormKey cell, string editorId)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        Native.CellDuplicateResult result;
        Call.Check(RadicleNative.PluginDuplicateInteriorCell(use.Pointer, envUse.Pointer, s.Key(cell), editorId, &result));
        return new CellDuplicate(FormKey.Required(result.Cell, "duplicated cell"), checked((int)result.References),
                                 checked((int)result.NavmeshesSkipped));
    }

    public CreatedWorldspace CreateWorldspace(string editorId)
    {
        using var use = Use();
        Native.FormKey worldspace, persistentCell;
        Call.Check(RadicleNative.PluginCreateWorldspace(use.Pointer, editorId, &worldspace, &persistentCell));
        return new CreatedWorldspace(FormKey.Required(worldspace, "worldspace"),
                                     FormKey.Required(persistentCell, "persistent cell"));
    }

    public string? SetWorldProperties(RadicleEnvironment env, FormKey world, string changesJson)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        WorldEditStatus status;
        IntPtr copiedFrom;
        Call.Check(RadicleNative.PluginSetWorldProperties(use.Pointer, envUse.Pointer, s.Key(world), changesJson,
                                                          &status, &copiedFrom));
        return Utf8.Read(copiedFrom);
    }

    public string? SetRegion(RadicleEnvironment env, FormKey region, string changesJson)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        RegionEditStatus status;
        IntPtr copiedFrom;
        Call.Check(RadicleNative.PluginSetRegion(use.Pointer, envUse.Pointer, s.Key(region), changesJson,
                                                 &status, &copiedFrom));
        return Utf8.Read(copiedFrom);
    }

    public FormKey CreateRegion(RadicleEnvironment env, FormKey worldspace, string editorId)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateRegion(use.Pointer, envUse.Pointer, s.Key(worldspace), editorId, &key));
        return FormKey.Required(key, "region");
    }

    public FormKey PlaceReference(RadicleEnvironment env, FormKey cell, FormKey baseKey, Vector3 position,
                                  Vector3 rotation, PlaceOptions? options = null)
    {
        options ??= new PlaceOptions();
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var at = stackalloc float[3];
        var angles = stackalloc float[3];
        WriteVector(at, position);
        WriteVector(angles, rotation);
        Native.FormKey key;
        Call.Check(RadicleNative.PluginPlaceReference(use.Pointer, envUse.Pointer, s.Key(cell), s.Key(baseKey), at,
                                                      angles, options.Persistent ? 1 : 0,
                                                      options.InitiallyDisabled ? 1 : 0, options.Scale is null ? 0 : 1,
                                                      options.Scale ?? 0, options.EditorId, &key));
        return FormKey.Required(key, "placed reference");
    }

    public CellGridMove MoveCellToGrid(RadicleEnvironment env, FormKey cell, int x, int y)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        Native.CellMoveResult result;
        Call.Check(RadicleNative.PluginMoveCellToGrid(use.Pointer, envUse.Pointer, s.Key(cell), x, y, &result));
        return new CellGridMove(result.Status, result.Relocated != 0, checked((int)result.IncomingTeleportsUpdated),
                                result.NavmeshLinksUpdated);
    }

    public int ApplyCellCleanup(RadicleEnvironment env, FormKey cell, CellCleanup cleanup)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var options = RadicleEnvironment.NativeCleanup(cleanup);
        nuint deleted;
        Call.Check(RadicleNative.PluginApplyCellCleanup(use.Pointer, envUse.Pointer, s.Key(cell), &options, &deleted));
        return checked((int)deleted);
    }

    public string ApplyWorkshopSetup(RadicleEnvironment env, WorkshopSetupRequest request)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var setup = RadicleEnvironment.NativeWorkshop(s, request);
        IntPtr json;
        Call.Check(RadicleNative.PluginApplyWorkshopSetup(use.Pointer, envUse.Pointer, &setup, &json));
        return Call.TakeText(json);
    }

    public string CreateCollection(RadicleEnvironment env, string requestJson)
    {
        using var use = Use();
        using var envUse = env.Use();
        IntPtr json;
        Call.Check(RadicleNative.PluginCreateCollection(use.Pointer, envUse.Pointer, requestJson, &json));
        return Call.TakeText(json);
    }

    public string CreateAuthoredReference(RadicleEnvironment env, string requestJson)
    {
        using var use = Use();
        using var envUse = env.Use();
        IntPtr json;
        Call.Check(RadicleNative.PluginCreateAuthoredReference(use.Pointer, envUse.Pointer, requestJson, &json));
        return Call.TakeText(json);
    }

    public MultiboundAssignment AssignMultibound(RadicleEnvironment env, FormKey? multibound,
                                                 IReadOnlyList<FormKey> references)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var keys = references.Select(key => s.Key(key)).ToArray();
        nuint changed;
        IntPtr skipped;
        Call.Check(RadicleNative.PluginAssignMultibound(use.Pointer, envUse.Pointer, multibound is null ? 0 : 1,
                                                        s.Key(multibound), (Native.FormKey*)s.AddArray(keys),
                                                        (nuint)keys.Length, &changed, &skipped));
        return new MultiboundAssignment(checked((int)changed), Call.TakeText(skipped));
    }

    public string AuditCells(RadicleEnvironment env, FormKey? cell = null, bool byModel = false, int rowLimit = 0)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.PluginAuditCells(use.Pointer, envUse.Pointer, cell is null ? 0 : 1, s.Key(cell),
                                                  byModel ? 1 : 0, checked((nuint)rowLimit), &json));
        return Call.TakeText(json);
    }

    public CellAuditRemoval ApplyCellAudit(RadicleEnvironment env, FormKey? cell = null, bool byModel = false)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        nuint duplicates, identical;
        Call.Check(RadicleNative.PluginApplyCellAudit(use.Pointer, envUse.Pointer, cell is null ? 0 : 1, s.Key(cell),
                                                      byModel ? 1 : 0, &duplicates, &identical));
        return new CellAuditRemoval(checked((int)duplicates), checked((int)identical));
    }

    public string ApplySettlementBlueprint(RadicleEnvironment env, string blueprintPath, FormKey? cell = null)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.PluginApplySettlementBlueprint(use.Pointer, envUse.Pointer, blueprintPath,
                                                                cell is null ? 0 : 1, s.Key(cell), &json));
        return Call.TakeText(json);
    }

    public string ImportWorldHeightmap(RadicleEnvironment env, FormKey world, string path, bool apply,
                                       HeightmapSettings? settings = null)
    {
        using var use = Use();
        using var envUse = env.Use();
        using var s = new NativeStrings();
        var options = RadicleEnvironment.NativeHeightmap(settings);
        IntPtr json;
        Call.Check(RadicleNative.PluginImportWorldHeightmap(use.Pointer, envUse.Pointer, s.Key(world), path,
                                                            settings is null ? null : &options, apply ? 1 : 0, &json));
        return Call.TakeText(json);
    }

    private static void WriteVector(float* target, Vector3 value)
    {
        target[0] = value.X;
        target[1] = value.Y;
        target[2] = value.Z;
    }
}
