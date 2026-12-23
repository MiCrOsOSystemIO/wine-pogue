# refuse.py PROGRAM...: runs it as on a system that keeps user namespaces from programs, by a filter for it and what it starts
import ctypes, os, struct, sys
machine = os.uname().machine
arch, unshare, clone, clone3 = {'x86_64': (0xc000003e, 272, 56, 435), 'aarch64': (0xc00000b7, 97, 220, 435)}[machine]
LD, JEQ, JSET, RET, ALLOW, ERRNO = 0x20, 0x15, 0x45, 0x06, 0x7fff0000, 0x00050000
code = [(LD, 0, 0, 4), (JEQ, 0, 8, arch), (LD, 0, 0, 0), (JEQ, 4, 0, clone3), (JEQ, 1, 0, clone), (JEQ, 0, 4, unshare),
        (LD, 0, 0, 16), (JSET, 1, 2, 0x10000000), (RET, 0, 0, ERRNO | 38), (RET, 0, 0, ERRNO | 1), (RET, 0, 0, ALLOW)]
raw = ctypes.create_string_buffer(b''.join(struct.pack('<HBBI', *c) for c in code))
class Program(ctypes.Structure): _fields_ = [('len', ctypes.c_ushort), ('filter', ctypes.c_void_p)]
libc = ctypes.CDLL(None, use_errno=True)
if libc.prctl(38, 1, 0, 0, 0) or libc.prctl(22, 2, ctypes.byref(Program(len(code), ctypes.addressof(raw))), 0, 0): sys.exit('no filter: ' + os.strerror(ctypes.get_errno()))
os.execvp(sys.argv[1], sys.argv[1:])
