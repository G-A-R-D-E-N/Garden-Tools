using System;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record UvdInfo(uint StoredCrc, bool CrcMatches, string Banner);

public static class PrevisFiles
{
    public static unsafe PrevisCdxRow[] ReadCdx(ReadOnlySpan<byte> bytes)
    {
        fixed (byte* data = bytes)
        {
            nuint count = 0;
            Call.Check(RadicleNative.PrevisCdxRows(data, (nuint)bytes.Length, null, 0, &count));
            var rows = new PrevisCdxRow[checked((int)count)];
            fixed (PrevisCdxRow* output = rows)
            {
                Call.Check(RadicleNative.PrevisCdxRows(data, (nuint)bytes.Length, output, count, &count));
            }
            return rows;
        }
    }

    public static unsafe UvdInfo ReadUvd(ReadOnlySpan<byte> bytes)
    {
        PrevisUvdHeader header;
        fixed (byte* data = bytes)
        {
            Call.Check(RadicleNative.PrevisUvdRead(data, (nuint)bytes.Length, &header));
        }
        var banner = Encoding.Latin1.GetString(bytes.Slice((int)header.BannerOffset, (int)header.BannerSize));
        return new UvdInfo(header.StoredCrc, header.CrcMatches != 0, banner);
    }
}
