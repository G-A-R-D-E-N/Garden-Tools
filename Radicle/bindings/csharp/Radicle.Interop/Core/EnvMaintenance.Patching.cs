using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using System.Threading;
using Radicle.Interop.Native;

namespace Radicle.Interop;

// Constraint: every result is a JSON document; generate honours cancellation between stages only and reports on the calling thread.
public static unsafe class PrevisOps
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void ProgressCallback(IntPtr user, IntPtr stage, nuint done, nuint total);

    static PrevisOps() => RadicleLibrary.Register();

    public static string Generate(RadicleEnvironment env, PluginFile patch, FormKey cell, string optionsJson,
        Action<string, int, int>? report = null, CancellationToken cancellation = default)
    {
        ArgumentNullException.ThrowIfNull(env);
        ArgumentNullException.ThrowIfNull(patch);
        using var use = env.Use();
        using var patchUse = patch.Use();
        using var s = new NativeStrings();
        var cancel = new int[1];
        ExceptionDispatchInfo? fault = null;
        ProgressCallback callback = (_, stage, done, total) =>
        {
            try
            {
                report?.Invoke(Utf8.Read(stage) ?? string.Empty, checked((int)done), checked((int)total));
            }
            catch (Exception ex)
            {
                fault ??= ExceptionDispatchInfo.Capture(ex);
                Volatile.Write(ref cancel[0], 1);
            }
        };
        using var registration = cancellation.Register(() => Volatile.Write(ref cancel[0], 1));
        byte* json = null;
        nuint size = 0;
        Status status;
        fixed (int* flag = cancel)
        {
            var progress = new Native.PrevisProgress { Report = Marshal.GetFunctionPointerForDelegate(callback), Cancel = (IntPtr)flag };
            status = RadicleNative.PrevisGenerate(patchUse.Pointer, use.Pointer, s.Key(cell), optionsJson, &progress, &json, &size);
        }
        GC.KeepAlive(callback);
        var result = status == Status.Ok ? Call.TakeText(json, size) : string.Empty;
        fault?.Throw();
        Call.Check(status);
        return result;
    }

    public static string Stamp(RadicleEnvironment env, PluginFile patch, FormKey cell, string optionsJson)
    {
        ArgumentNullException.ThrowIfNull(env);
        ArgumentNullException.ThrowIfNull(patch);
        using var use = env.Use();
        using var patchUse = patch.Use();
        using var s = new NativeStrings();
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisStamp(patchUse.Pointer, use.Pointer, s.Key(cell), optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string Disable(RadicleEnvironment env, PluginFile patch, FormKey cell, string? optionsJson = null)
    {
        ArgumentNullException.ThrowIfNull(env);
        ArgumentNullException.ThrowIfNull(patch);
        using var use = env.Use();
        using var patchUse = patch.Use();
        using var s = new NativeStrings();
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisDisable(patchUse.Pointer, use.Pointer, s.Key(cell), optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string PlanJson(RadicleEnvironment env, FormKey cell, string optionsJson)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use();
        using var s = new NativeStrings();
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisPlanJson(use.Pointer, s.Key(cell), optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string BakeOc(string optionsJson)
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisBakeOc(optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string WriteContainer(string optionsJson)
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisWriteContainer(optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string ResolveOcTemplate(FormKey cell, string optionsJson)
    {
        using var s = new NativeStrings();
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.PrevisResolveOcTemplate(s.Key(cell), optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }
}

public sealed record BatchTargets(IReadOnlyList<FormKey> References, int Cells);

public sealed record CellCleanup(CleanupMode Mode, int? MaxCount = null, bool ByModel = false);

public sealed record WorkshopSetupRequest(FormKey Workbench, FormKey PrimitiveKeyword, FormKey? Primitive = null,
                                          FormKey? Location = null, FormKey? PrimitiveBase = null,
                                          Vector3? PrimitiveSize = null);

public sealed record HeightmapSettings(int? MinX = null, int? MinY = null, int? MaxX = null, int? MaxY = null,
                                       float? Offset = null, float? Scale = null,
                                       HeightmapFormat Format = HeightmapFormat.Auto, uint RawWidth = 0);

public sealed unsafe partial class RadicleEnvironment
{
    public string CheckNavmesh(FormKey navmesh)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvCheckNavmesh(use.Pointer, s.Key(navmesh), &json));
        return Call.TakeText(json);
    }

    public string AuditNavmeshes(FormKey scope, bool scopeIsWorld = false)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvAuditNavmeshes(use.Pointer, s.Key(scope), scopeIsWorld ? 1 : 0, &json));
        return Call.TakeText(json);
    }

    /// <summary>Replaces the string tables the patch builders copy localized text from.</summary>
    public void LoadCopyStrings(AssetResolver assets, string language)
    {
        ArgumentNullException.ThrowIfNull(assets);
        ArgumentNullException.ThrowIfNull(language);
        using var use = Use();
        using var assetUse = assets.Use();
        Call.Check(RadicleNative.EnvLoadCopyStrings(use.Pointer, language, assetUse.Pointer));
    }

    public BatchTargets CollectBatchTargets(BatchScope scope, IReadOnlyList<FormKey>? references = null,
                                            FormKey? cell = null, FormKey? matchBase = null)
    {
        using var use = Use();
        using var s = new NativeStrings();
        var keys = (references ?? Array.Empty<FormKey>()).Select(key => s.Key(key)).ToArray();
        var selection = new Native.BatchSelection
        {
            Scope = (int)scope,
            References = s.AddArray(keys),
            ReferenceCount = (nuint)keys.Length,
            Cell = s.Key(cell),
            HasMatchBase = matchBase is null ? 0 : 1,
            MatchBase = s.Key(matchBase),
        };
        Native.FormKey* items;
        nuint count, cells;
        Call.Check(RadicleNative.EnvCollectBatchTargets(use.Pointer, &selection, &items, &count, &cells));
        try
        {
            return new BatchTargets(Call.Copy<Native.FormKey>((IntPtr)items, count)
                                        .Select(key => FormKey.Required(key, "batch target")).ToArray(),
                                    checked((int)cells));
        }
        finally { RadicleNative.FreeFormKeys(items); }
    }

    public string PlanCellCleanup(FormKey cell, CellCleanup cleanup)
    {
        using var use = Use();
        using var s = new NativeStrings();
        var options = NativeCleanup(cleanup);
        IntPtr json;
        Call.Check(RadicleNative.EnvPlanCellCleanup(use.Pointer, s.Key(cell), &options, &json));
        return Call.TakeText(json);
    }

    public string ValidateWorkshopSetup(WorkshopSetupRequest request)
    {
        using var use = Use();
        using var s = new NativeStrings();
        var setup = NativeWorkshop(s, request);
        IntPtr json;
        Call.Check(RadicleNative.EnvValidateWorkshopSetup(use.Pointer, &setup, &json));
        return Call.TakeText(json);
    }

    public string PlanCollection(string requestJson)
    {
        using var use = Use();
        IntPtr json;
        Call.Check(RadicleNative.EnvPlanCollection(use.Pointer, requestJson, &json));
        return Call.TakeText(json);
    }

    public string PlanSettlementBlueprint(string blueprintPath, FormKey? cell = null)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr json;
        Call.Check(RadicleNative.EnvPlanSettlementBlueprint(use.Pointer, blueprintPath, cell is null ? 0 : 1,
                                                            s.Key(cell), &json));
        return Call.TakeText(json);
    }

    public string ExportWorldHeightmap(FormKey world, string path, HeightmapSettings? settings = null)
    {
        using var use = Use();
        using var s = new NativeStrings();
        var options = NativeHeightmap(settings);
        IntPtr json;
        Call.Check(RadicleNative.EnvExportWorldHeightmap(use.Pointer, s.Key(world), path,
                                                         settings is null ? null : &options, &json));
        return Call.TakeText(json);
    }

    internal static Native.CleanupOptions NativeCleanup(CellCleanup cleanup) => new()
    {
        Mode = cleanup.Mode,
        HasMaxCount = cleanup.MaxCount is null ? 0 : 1,
        MaxCount = checked((nuint)(cleanup.MaxCount ?? 0)),
        ByModel = cleanup.ByModel ? 1 : 0,
    };

    internal static Native.WorkshopSetup NativeWorkshop(NativeStrings s, WorkshopSetupRequest request)
    {
        var setup = new Native.WorkshopSetup
        {
            Workbench = s.Key(request.Workbench),
            PrimitiveKeyword = s.Key(request.PrimitiveKeyword),
            HasPrimitive = request.Primitive is null ? 0 : 1,
            Primitive = s.Key(request.Primitive),
            HasLocation = request.Location is null ? 0 : 1,
            Location = s.Key(request.Location),
            HasPrimitiveBase = request.PrimitiveBase is null ? 0 : 1,
            PrimitiveBase = s.Key(request.PrimitiveBase),
            HasPrimitiveSize = request.PrimitiveSize is null ? 0 : 1,
        };
        if (request.PrimitiveSize is { } size)
        {
            setup.PrimitiveSize[0] = size.X;
            setup.PrimitiveSize[1] = size.Y;
            setup.PrimitiveSize[2] = size.Z;
        }
        return setup;
    }

    internal static Native.HeightmapOptions NativeHeightmap(HeightmapSettings? settings) => settings is null
        ? default
        : new Native.HeightmapOptions
        {
            HasMinX = settings.MinX is null ? 0 : 1,
            MinX = settings.MinX ?? 0,
            HasMinY = settings.MinY is null ? 0 : 1,
            MinY = settings.MinY ?? 0,
            HasMaxX = settings.MaxX is null ? 0 : 1,
            MaxX = settings.MaxX ?? 0,
            HasMaxY = settings.MaxY is null ? 0 : 1,
            MaxY = settings.MaxY ?? 0,
            HasOffset = settings.Offset is null ? 0 : 1,
            Offset = settings.Offset ?? 0,
            HasScale = settings.Scale is null ? 0 : 1,
            Scale = settings.Scale ?? 0,
            Format = (int)settings.Format,
            RawWidth = settings.RawWidth,
        };
}
