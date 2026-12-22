// mscorlib.Extensions: the part of Silverlight's core library the phone keeps beside mscorlib. ProtectedData encrypts
// what an app stores (Gameloft's games keep their sign-ins with it) for the user, with crypt32 as on the phone.
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace System.Security.Cryptography
{
    public static class ProtectedData
    {
        [StructLayout(LayoutKind.Sequential)]
        struct Blob { public int Size; public IntPtr Data; }

        const int CRYPTPROTECT_UI_FORBIDDEN = 1;

        [DllImport("crypt32.dll", SetLastError = true, ExactSpelling = true)]
        static extern unsafe int CryptProtectData(Blob* input, IntPtr description, Blob* entropy, IntPtr reserved, IntPtr prompt, int flags, Blob* output);
        [DllImport("crypt32.dll", SetLastError = true, ExactSpelling = true)]
        static extern unsafe int CryptUnprotectData(Blob* input, IntPtr description, Blob* entropy, IntPtr reserved, IntPtr prompt, int flags, Blob* output);
        [DllImport("kernel32.dll", ExactSpelling = true)]
        static extern IntPtr LocalFree(IntPtr memory);

        public static byte[] Protect(byte[] userData, byte[] optionalEntropy)
        {
            if (userData == null) throw new ArgumentNullException(nameof(userData));
            return Run(true, userData, optionalEntropy);
        }

        public static byte[] Unprotect(byte[] encryptedData, byte[] optionalEntropy)
        {
            if (encryptedData == null) throw new ArgumentNullException(nameof(encryptedData));
            return Run(false, encryptedData, optionalEntropy);
        }

        static unsafe byte[] Run(bool protect, byte[] data, byte[] entropy)
        {
            // an empty array has no address: crypt32 wants one all the same
            byte none = 0;
            fixed (byte* d = data, e = entropy)
            {
                Blob input = new Blob { Size = data.Length, Data = (IntPtr)(d != null ? d : &none) }, output = default;
                Blob extra = new Blob { Size = entropy?.Length ?? 0, Data = (IntPtr)e };
                Blob* more = extra.Size != 0 ? &extra : null;
                int ok = protect ? CryptProtectData(&input, IntPtr.Zero, more, IntPtr.Zero, IntPtr.Zero, CRYPTPROTECT_UI_FORBIDDEN, &output)
                                 : CryptUnprotectData(&input, IntPtr.Zero, more, IntPtr.Zero, IntPtr.Zero, CRYPTPROTECT_UI_FORBIDDEN, &output);
                if (ok == 0) throw new CryptographicException(new Win32Exception(Marshal.GetLastWin32Error()).Message);
                try
                {
                    var result = new byte[output.Size];
                    if (output.Size != 0) Marshal.Copy(output.Data, result, 0, output.Size);
                    return result;
                }
                finally
                {
                    if (output.Data != IntPtr.Zero)
                    {
                        new Span<byte>((void*)output.Data, output.Size).Clear();
                        LocalFree(output.Data);
                    }
                }
            }
        }
    }
}
