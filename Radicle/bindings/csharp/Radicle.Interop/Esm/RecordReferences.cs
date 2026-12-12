using System;
using System.Collections.Generic;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record RecordReferenceHit(FormKey Record, int PluginIndex, string Subrecord, ulong Offset);

public sealed unsafe partial class RadicleEnvironment
{
    // Invariant: hits are the records that link to key, in load order; PluginIndex is the version holding the link and an unknown key gives an empty list.
    public IReadOnlyList<RecordReferenceHit> ReferencedBy(FormKey key)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.ReferenceHit* hits;
        nuint count;
        Call.Check(RadicleNative.EnvReferencedBy(use.Pointer, strings.Key(key), &hits, &count));
        return TakeHits(hits, count);
    }

    private static RecordReferenceHit[] TakeHits(Native.ReferenceHit* hits, nuint count)
    {
        try
        {
            var result = new RecordReferenceHit[checked((int)count)];
            for (var i = 0; i < result.Length; ++i)
                result[i] = new RecordReferenceHit(FormKey.Required(hits[i].Record, "reference hit record"),
                    checked((int)hits[i].PluginIndex), Signature(hits[i].Subrecord), hits[i].Offset);
            return result;
        }
        finally { if (hits != null) RadicleNative.FreeReferenceHits(hits); }
    }
}
