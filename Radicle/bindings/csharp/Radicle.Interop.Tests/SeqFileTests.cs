using Radicle.Interop;
using Xunit;

namespace Radicle.Interop.Tests;

public sealed class SeqFileTests
{
    [Fact]
    public void Entries_come_back_as_stored_and_a_torn_file_throws()
    {
        Assert.Equal(new[] { 0x01000800u, 0x000A3BC1u }, SeqFile.Parse([0x00, 0x08, 0x00, 0x01, 0xC1, 0x3B, 0x0A, 0x00]));
        Assert.Empty(SeqFile.Parse([]));
        Assert.Throws<RadicleException>(() => SeqFile.Parse([1, 2, 3]));
    }
}
