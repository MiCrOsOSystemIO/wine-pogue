/* Linked first into ARM64X DLLs made from C++ (scripts/build-openal.sh). Clang calls the ARM64EC entry thunk (x64 code's way
 * into a function) of a function returning a small C++ object through a hidden pointer the same as that of a function
 * with the same arguments returning a plain value, though the two pass their arguments differently, and the linker keeps the
 * first of a name for both. These functions have it keep the plain ones: x64 code calls the DLL's C functions.
 * scripts/check-arm64ec-thunks.py checks the DLL. */
typedef long long i;
i thunk0(void) { return 0; }
i thunk1(i a) { return a; }
i thunk2(i a, i b) { return a + b; }
i thunk3(i a, i b, i c) { return a + b + c; }
i thunk4(i a, i b, i c, i d) { return a + b + c + d; }
i thunk5(i a, i b, i c, i d, i e) { return a + b + c + d + e; }
i thunk6(i a, i b, i c, i d, i e, i f) { return a + b + c + d + e + f; }
i thunk7(i a, i b, i c, i d, i e, i f, i g) { return a + b + c + d + e + f + g; }
i thunk8(i a, i b, i c, i d, i e, i f, i g, i h) { return a + b + c + d + e + f + g + h; }
