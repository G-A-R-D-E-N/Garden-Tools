using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record Ba2Entry(string Path, uint NameHash, uint ExtensionHash, uint DirectoryHash, ulong UnpackedSize,
                              int ChunkCount, ushort Width, ushort Height, byte MipCount, byte DxgiFormat,
                              byte TextureFlags, byte TileMode);

public readonly record struct AssetLocation(AssetOrigin Origin, int ArchiveIndex, int EntryIndex);

// Invariant: a file in a loose asset root; ModifiedUtc is its last write time.
public readonly record struct LooseAsset(string HostPath, ulong Size, DateTime ModifiedUtc);

public sealed record AssetListing(string Path, AssetLocation Location, ulong Size, bool Shadowed);

public sealed record AssetContent(AssetListing Listing, byte[] Bytes);

public sealed unsafe class Ba2Archive : IDisposable
{
    private readonly Ba2Handle _handle;
    private readonly AssetResolver? _owner;

    static Ba2Archive() => RadicleLibrary.Register();

    internal Ba2Archive(IntPtr handle, bool owned, AssetResolver? owner = null)
    {
        _handle = new Ba2Handle(handle, owned);
        _owner = owner;
    }

    internal HandleUse Use() => new(_handle, nameof(Ba2Archive));

    internal HandleUse OwnerUse() => _owner is null ? default : _owner.Use();

    public static Ba2Archive Open(string path)
    {
        IntPtr handle;
        Call.Check(RadicleNative.Ba2Open(path, &handle));
        return new Ba2Archive(handle, owned: true);
    }

    public Ba2Kind Kind => Info().Kind;
    public uint Version => Info().Version;
    public bool HasNameTable => Info().HasNameTable != 0;
    public int Count => (int)Info().EntryCount;

    public Ba2Entry Entry(int index)
    {
        using var owner = OwnerUse();
        using var use = Use();
        Ba2EntryInfo e;
        Call.Check(RadicleNative.Ba2GetEntry(use.Pointer, (nuint)index, &e));
        return new Ba2Entry(Utf8.Read(e.Path) ?? string.Empty, e.NameHash, e.ExtensionHash, e.DirectoryHash,
                            e.UnpackedSize, (int)e.ChunkCount, e.Width, e.Height, e.MipCount, e.DxgiFormat,
                            e.TextureFlags, e.TileMode);
    }

    public IEnumerable<Ba2Entry> Entries => Enumerable.Range(0, Count).Select(Entry);

    public unsafe string FilterEntries(string? filter, string? mode, int limit)
    {
        using var owner = OwnerUse();
        using var use = Use();
        byte* outJson = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2FilterEntries(use.Pointer, filter, mode, checked((nuint)limit), &outJson, &outSize));
        return Call.TakeText(outJson, outSize);
    }

    public int? Find(string path)
    {
        using var owner = OwnerUse();
        using var use = Use();
        nuint index;
        return Call.Found(RadicleNative.Ba2Find(use.Pointer, path, &index)) ? (int)index : null;
    }

    public byte[] Extract(int index)
    {
        using var owner = OwnerUse();
        using var use = Use();
        byte* bytes;
        nuint size;
        Call.Check(RadicleNative.Ba2Extract(use.Pointer, (nuint)index, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    private Ba2Info Info()
    {
        using var owner = OwnerUse();
        using var use = Use();
        Ba2Info info;
        Call.Check(RadicleNative.Ba2GetInfo(use.Pointer, &info));
        return info;
    }

    public void Dispose() => _handle.Dispose();
}

public static unsafe class Ba2Writer
{
    static Ba2Writer() => RadicleLibrary.Register();

    public static byte[] General(params (string Path, byte[] Data)[] files) => General(files, 1, false);

    public static byte[] General(IEnumerable<(string Path, byte[] Data)> files, uint version, bool compress) =>
        Write(files, version, compress, textures: false);

    public static byte[] Textures(IEnumerable<(string Path, byte[] Dds)> files, uint version, bool compress) =>
        Write(files, version, compress, textures: true);

    private static byte[] Write(IEnumerable<(string Path, byte[] Data)> files, uint version, bool compress, bool textures)
    {
        ArgumentNullException.ThrowIfNull(files);
        var items = files.ToArray();
        for (var i = 0; i < items.Length; i++)
        {
            if (items[i].Path is null || items[i].Data is null) throw new ArgumentException($"File {i} has a null Path or Data.", nameof(files));
        }
        using var strings = new NativeStrings();
        var pins = new List<GCHandle>();
        try
        {
            var native = new Ba2File[items.Length];
            for (var i = 0; i < items.Length; i++)
            {
                var pin = GCHandle.Alloc(items[i].Data, GCHandleType.Pinned);
                pins.Add(pin);
                native[i] = new Ba2File { Path = strings.Add(items[i].Path), Data = pin.AddrOfPinnedObject(), Size = (nuint)items[i].Data.Length };
            }
            byte* bytes;
            nuint size;
            fixed (Ba2File* first = native)
                Call.Check(textures
                    ? RadicleNative.Ba2WriteTextures(first, (nuint)native.Length, version, compress ? 1 : 0, &bytes, &size)
                    : RadicleNative.Ba2WriteGeneral(first, (nuint)native.Length, version, compress ? 1 : 0, &bytes, &size));
            return Call.TakeBytes(bytes, size);
        }
        finally
        {
            foreach (var pin in pins) pin.Free();
        }
    }
}

public sealed unsafe class AssetResolver : IDisposable
{
    private readonly AssetsHandle _handle;

    static AssetResolver() => RadicleLibrary.Register();

    private AssetResolver(IntPtr handle) => _handle = new AssetsHandle(handle);

    internal HandleUse Use() => new(_handle, nameof(AssetResolver));

    /// <summary>Invariant: empty and duplicate roots are dropped, so this can be fewer than the roots given at open.</summary>
    public int RootCount
    {
        get
        {
            using var use = Use();
            return checked((int)RadicleNative.AssetsRootCount(use.Pointer));
        }
    }

    public static IReadOnlyList<string> ArchiveLoadOrder(string dataDirectory, IEnumerable<string> iniArchives,
                                                        IEnumerable<string> plugins)
    {
        using var s = new NativeStrings();
        var ini = iniArchives.Select(s.Add).ToArray();
        var names = plugins.Select(s.Add).ToArray();
        IntPtr* paths;
        nuint count;
        fixed (IntPtr* i = ini)
        fixed (IntPtr* p = names)
        {
            Call.Check(RadicleNative.ArchiveLoadOrder(dataDirectory, i, (nuint)ini.Length, p, (nuint)names.Length, &paths, &count));
        }
        return Call.TakeStrings(paths, count);
    }

    /// <summary>Invariant: a null instance directory reads My Games; a null profile is the instance's selected one.</summary>
    public static IReadOnlyList<string> IniArchiveList(string? instanceDirectory, string? profile)
    {
        IntPtr* names;
        nuint count;
        Call.Check(RadicleNative.IniArchiveList(instanceDirectory, profile, &names, &count));
        return Call.TakeStrings(names, count);
    }

    /// <summary>Invariant: roots are ordered high to low priority; a file name found in an earlier root wins.</summary>
    public static IReadOnlyList<string> ArchiveLoadOrderRoots(IEnumerable<string> roots, IEnumerable<string> iniArchives,
                                                             IEnumerable<string> plugins)
    {
        using var s = new NativeStrings();
        var rootPaths = roots.Select(s.Add).ToArray();
        var ini = iniArchives.Select(s.Add).ToArray();
        var names = plugins.Select(s.Add).ToArray();
        IntPtr* paths;
        nuint count;
        fixed (IntPtr* r = rootPaths)
        fixed (IntPtr* i = ini)
        fixed (IntPtr* p = names)
        {
            var rootList = new StringList { Items = (IntPtr)r, Count = (nuint)rootPaths.Length };
            var iniList = new StringList { Items = (IntPtr)i, Count = (nuint)ini.Length };
            var pluginList = new StringList { Items = (IntPtr)p, Count = (nuint)names.Length };
            Call.Check(RadicleNative.ArchiveLoadOrderRoots(&rootList, &iniList, &pluginList, &paths, &count));
        }
        return Call.TakeStrings(paths, count);
    }

    public static IReadOnlyList<CheckFinding> CheckIntegrity(IEnumerable<string> archives)
    {
        using var s = new NativeStrings();
        var paths = archives.Select(s.Add).ToArray();
        IntPtr* rows;
        nuint count;
        fixed (IntPtr* p = paths) Call.Check(RadicleNative.ArchiveCheckIntegrity(p, (nuint)paths.Length, &rows, &count));
        return Call.TakeStrings(rows, count).Select(CheckFinding.Parse).ToArray();
    }

    public static AssetResolver Open(string? dataDirectory, IEnumerable<string> archives)
    {
        using var s = new NativeStrings();
        var paths = archives.Select(s.Add).ToArray();
        IntPtr handle;
        fixed (IntPtr* p = paths) Call.Check(RadicleNative.AssetsOpen(dataDirectory, p, (nuint)paths.Length, &handle));
        return new AssetResolver(handle);
    }

    public static AssetResolver OpenRoots(IEnumerable<string> roots, IEnumerable<string> archives)
    {
        using var s = new NativeStrings();
        var rootPaths = roots.Select(s.Add).ToArray();
        var archivePaths = archives.Select(s.Add).ToArray();
        IntPtr handle;
        fixed (IntPtr* r = rootPaths)
        fixed (IntPtr* p = archivePaths)
            Call.Check(RadicleNative.AssetsOpenRoots(r, (nuint)rootPaths.Length, p, (nuint)archivePaths.Length, &handle));
        return new AssetResolver(handle);
    }

    public int ArchiveCount
    {
        get
        {
            using var use = Use();
            return (int)RadicleNative.AssetsArchiveCount(use.Pointer);
        }
    }

    public Ba2Archive Archive(int index)
    {
        using var use = Use();
        IntPtr ba2;
        Call.Check(RadicleNative.AssetsGetArchive(use.Pointer, (nuint)index, &ba2));
        return new Ba2Archive(ba2, owned: false, owner: this);
    }

    public AssetLocation? Locate(string path)
    {
        using var use = Use();
        Native.AssetLocation location;
        return Call.Found(RadicleNative.AssetsLocate(use.Pointer, path, &location))
            ? new AssetLocation(location.Origin, (int)location.ArchiveIndex, (int)location.EntryIndex)
            : null;
    }

    public LooseAsset? LocateLoose(string path)
    {
        using var use = Use();
        byte* host = null;
        nuint hostSize = 0;
        ulong size = 0;
        long filetime = 0;
        if (!Call.Found(RadicleNative.AssetsLocateLoose(use.Pointer, path, &host, &hostSize, &size, &filetime))) return null;
        return new LooseAsset(Call.TakeText(host, hostSize), size, DateTime.FromFileTimeUtc(filetime));
    }

    public IReadOnlyList<AssetListing> List(string? prefix = null, string? extension = null, bool includeShadowed = false)
    {
        using var use = Use();
        IntPtr list;
        Call.Check(RadicleNative.AssetsList(use.Pointer, prefix, extension, includeShadowed ? 1 : 0, &list));
        try
        {
            var count = (int)RadicleNative.AssetListCount(list);
            var items = new List<AssetListing>(count);
            for (var i = 0; i < count; i++)
            {
                Native.AssetListEntry e;
                Call.Check(RadicleNative.AssetListGet(list, (nuint)i, &e));
                items.Add(new AssetListing(Utf8.Read(e.Path) ?? string.Empty,
                    new AssetLocation(e.Location.Origin, (int)e.Location.ArchiveIndex, (int)e.Location.EntryIndex), e.Size, e.Shadowed != 0));
            }
            return items;
        }
        finally { RadicleNative.AssetListDestroy(list); }
    }

    // Constraint: reads every listed entry by list position, so shadowed copies return their own bytes rather than the winner's.
    public IReadOnlyList<AssetContent> ReadListed(string? prefix = null, string? extension = null, bool includeShadowed = false)
        => ReadListed(prefix, extension, includeShadowed, 256UL * 1024 * 1024);

    public IReadOnlyList<AssetContent> ReadListed(string? prefix, string? extension, bool includeShadowed, ulong maxBytes, int maxEntries = 16384)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(maxEntries);
        using var use = Use();
        IntPtr list;
        Call.Check(RadicleNative.AssetsList(use.Pointer, prefix, extension, includeShadowed ? 1 : 0, &list));
        try
        {
            var listed = (ulong)RadicleNative.AssetListCount(list);
            if (listed > (ulong)maxEntries) throw new InvalidOperationException($"Asset list exceeds the {maxEntries}-entry limit.");
            var count = (int)listed;
            var items = new List<AssetContent>(count);
            ulong total = 0;
            for (var i = 0; i < count; i++)
            {
                Native.AssetListEntry e;
                Call.Check(RadicleNative.AssetListGet(list, (nuint)i, &e));
                if (e.Size > maxBytes - total) throw new InvalidOperationException("Listed assets exceed the byte limit.");
                var listing = new AssetListing(Utf8.Read(e.Path) ?? string.Empty,
                    new AssetLocation(e.Location.Origin, (int)e.Location.ArchiveIndex, (int)e.Location.EntryIndex), e.Size, e.Shadowed != 0);
                byte* bytes;
                nuint size;
                Call.Check(RadicleNative.AssetListRead(use.Pointer, list, (nuint)i, &bytes, &size));
                if ((ulong)size > maxBytes - total)
                {
                    if (bytes != null) RadicleNative.FreeBytes(bytes);
                    throw new InvalidOperationException("Listed assets exceed the byte limit.");
                }
                total += (ulong)size;
                items.Add(new AssetContent(listing, Call.TakeBytes(bytes, size)));
            }
            return items;
        }
        finally { RadicleNative.AssetListDestroy(list); }
    }

    public byte[]? Read(string path)
    {
        using var use = Use();
        byte* bytes;
        nuint size;
        Native.AssetLocation location;
        return Call.Found(RadicleNative.AssetsRead(use.Pointer, path, &bytes, &size, &location)) ? Call.TakeBytes(bytes, size) : null;
    }

    public FaceEmotionsTable? ReadFaceEmotions()
    {
        using var use = Use();
        Native.FaceEmotions* raw = null;
        return Call.Found(RadicleNative.FaceEmotionsRead(use.Pointer, &raw))
            ? FaceEmotionsTable.Take(raw)
            : null;
    }

    public void Dispose() => _handle.Dispose();
}
