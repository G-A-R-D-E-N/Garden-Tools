using System;
using System.Collections.Generic;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record SaveHeader(
    uint Version,
    uint SaveNumber,
    string PlayerName,
    uint Level,
    string Location,
    string Playtime,
    string Race,
    ushort Sex,
    float CurrentXp,
    float RequiredXp,
    ulong Filetime,
    uint ScreenshotWidth,
    uint ScreenshotHeight,
    byte[] Screenshot,
    byte FormVersion,
    string GameVersion,
    IReadOnlyList<string> Plugins,
    IReadOnlyList<string> LightPlugins)
{
    public static unsafe SaveHeader Parse(ReadOnlySpan<byte> bytes)
    {
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.SaveHeaderParse(bytes.IsEmpty ? null : pointer, (nuint)bytes.Length, &handle));
        }
        try
        {
            SaveHeaderInfo info = default;
            Call.Check(RadicleNative.SaveHeaderGetInfo(handle, &info));
            return new SaveHeader(
                info.Version,
                info.SaveNumber,
                Utf8.Read(info.PlayerName) ?? string.Empty,
                info.Level,
                Utf8.Read(info.Location) ?? string.Empty,
                Utf8.Read(info.Playtime) ?? string.Empty,
                Utf8.Read(info.Race) ?? string.Empty,
                info.Sex,
                info.CurrentXp,
                info.RequiredXp,
                info.Filetime,
                info.ScreenshotWidth,
                info.ScreenshotHeight,
                Utf8.Raw(info.Screenshot, info.ScreenshotSize),
                info.FormVersion,
                Utf8.Read(info.GameVersion) ?? string.Empty,
                ReadPlugins(handle, PluginKind.Full, info.PluginCount),
                ReadPlugins(handle, PluginKind.Light, info.LightPluginCount));
        }
        finally { RadicleNative.SaveHeaderFree(handle); }
    }

    private static unsafe string[] ReadPlugins(IntPtr handle, PluginKind kind, nuint count)
    {
        var names = new string[checked((int)count)];
        for (var index = 0; index < names.Length; ++index)
        {
            IntPtr name = IntPtr.Zero;
            Call.Check(RadicleNative.SaveHeaderPlugin(handle, kind, (nuint)index, &name));
            names[index] = Utf8.Read(name) ?? string.Empty;
        }
        return names;
    }
}

public sealed record SaveHealthReport(
    uint SaveVersion,
    uint SaveNumber,
    uint PlayerLevel,
    uint StringTableCount,
    uint StringTableCap,
    double StringTableUsageRatio,
    bool StringTableBloated,
    uint PluginCount,
    uint LightPluginCount,
    uint MissingPluginCount,
    uint MissingLightPluginCount,
    uint ScriptDefCount,
    uint ScriptInstanceCount,
    uint UnattachedInstanceCount,
    uint UndefinedElementCount,
    uint ActiveThreadCount,
    uint ChangeFormCount,
    uint OrphanChangeFormCount,
    uint GlobalVariableCount,
    F4seCosaveStatus F4seStatus,
    uint F4seVersion,
    uint F4seRuntimeVersion,
    uint F4sePluginCount,
    uint F4seChunkCount)
{
    /// <summary>Invariant: an .f4se file with the save's name beside it is read as its co-save; plugins missing from activePlugins are counted.</summary>
    public static unsafe SaveHealthReport ReadFile(string savePath, IReadOnlyList<string>? activePlugins = null)
    {
        using var owned = new NativeStrings();
        var names = owned.AddAll(activePlugins);
        SaveHealth h = default;
        fixed (IntPtr* namePointer = names)
        {
            Call.Check(RadicleNative.SaveAnalyzeFile(savePath, namePointer, (nuint)names.Length, &h));
        }
        return new SaveHealthReport(
            h.SaveVersion, h.SaveNumber, h.PlayerLevel, h.StringTableCount, h.StringTableCap, h.StringTableUsageRatio,
            h.StringTableBloated != 0, h.PluginCount, h.LightPluginCount, h.MissingPluginCount, h.MissingLightPluginCount,
            h.ScriptDefCount, h.ScriptInstanceCount, h.UnattachedInstanceCount, h.UndefinedElementCount, h.ActiveThreadCount,
            h.ChangeFormCount, h.OrphanChangeFormCount, h.GlobalVariableCount, h.F4seStatus, h.F4seVersion,
            h.F4seRuntimeVersion, h.F4sePluginCount, h.F4seChunkCount);
    }
}

public readonly record struct SavedMapMarker(
    uint FormId,
    byte Flags,
    bool Visible,
    bool CanTravelTo,
    bool Discovered)
{
    internal static SavedMapMarker FromNative(SaveMapMarker raw) =>
        new(raw.FormId, raw.Flags, raw.Visible != 0, raw.CanTravelTo != 0, raw.Discovered != 0);
}

public sealed class SavedMapMarkers : IDisposable
{
    private IntPtr _handle;

    private SavedMapMarkers(IntPtr handle) => _handle = handle;

    ~SavedMapMarkers() => Release();

    public static unsafe SavedMapMarkers Open(ReadOnlySpan<byte> bytes)
    {
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.SaveMarkersOpen(bytes.IsEmpty ? null : pointer, (nuint)bytes.Length, &handle));
        }
        return new SavedMapMarkers(handle);
    }

    public unsafe int Count
    {
        get
        {
            var handle = RequireHandle();
            nuint count = 0;
            Call.Check(RadicleNative.SaveMarkersCount(handle, &count));
            return checked((int)count);
        }
    }

    public unsafe SavedMapMarker At(int index)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        var handle = RequireHandle();
        SaveMapMarker raw = default;
        Call.Check(RadicleNative.SaveMarkersAt(handle, (nuint)index, &raw));
        return SavedMapMarker.FromNative(raw);
    }

    public unsafe bool TryLookup(uint formId, out SavedMapMarker marker)
    {
        var handle = RequireHandle();
        SaveMapMarker raw = default;
        int found = 0;
        Call.Check(RadicleNative.SaveMarkersLookup(handle, formId, &raw, &found));
        if (found == 0)
        {
            marker = default;
            return false;
        }
        marker = SavedMapMarker.FromNative(raw);
        return true;
    }

    public IReadOnlyList<SavedMapMarker> ReadAll()
    {
        var count = Count;
        var items = new SavedMapMarker[count];
        for (var i = 0; i < count; ++i)
        {
            items[i] = At(i);
        }
        return items;
    }

    public void Dispose()
    {
        Release();
        GC.SuppressFinalize(this);
    }

    private IntPtr RequireHandle()
    {
        var handle = System.Threading.Volatile.Read(ref _handle);
        ObjectDisposedException.ThrowIf(handle == IntPtr.Zero, this);
        return handle;
    }

    private void Release()
    {
        var handle = System.Threading.Interlocked.Exchange(ref _handle, IntPtr.Zero);
        if (handle != IntPtr.Zero)
        {
            RadicleNative.SaveMarkersFree(handle);
        }
    }
}
