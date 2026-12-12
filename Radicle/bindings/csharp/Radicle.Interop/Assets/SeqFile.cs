using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public static class SeqFile
{
    /// <summary>Invariant: the entries of a .seq (a plugin's start-game-enabled quests) are raw FormIDs in file order, never resolved against a load order.</summary>
    public static unsafe uint[] Parse(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) return [];
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.SeqParse(pointer, (nuint)bytes.Length, &handle));
        }
        using var seq = new SeqHandle(handle);
        nuint count = 0;
        Call.Check(RadicleNative.SeqEntryCount(handle, &count));
        var entries = new uint[checked((int)count)];
        for (var index = 0; index < entries.Length; ++index)
        {
            uint formId = 0;
            Call.Check(RadicleNative.SeqEntryFormId(handle, (nuint)index, &formId));
            entries[index] = formId;
        }
        return entries;
    }
}
