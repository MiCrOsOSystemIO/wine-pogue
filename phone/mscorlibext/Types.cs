using System;
using System.Runtime.CompilerServices;

// .NET Core has this one in its own core library
[assembly: TypeForwardedTo(typeof(Lazy<,>))]

namespace System.Runtime.CompilerServices
{
    /* how the phone's compiler may treat a method: only a hint, the .NET runtime uses SIMD instructions as it sees fit */
    [Flags]
    public enum CodeGenerationFlags { EnableFPIntrinsicsUsingSIMD = 1 }

    public sealed class CodeGenerationAttribute : Attribute
    {
        readonly CodeGenerationFlags flags;
        public CodeGenerationAttribute(CodeGenerationFlags flags) { this.flags = flags; }
        public int CodeGenerationFlags => (int)flags;
    }
}
