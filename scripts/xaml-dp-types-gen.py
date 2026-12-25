#!/usr/bin/env python3
"""Generate dlls/windows.ui.xaml/dp_types_gen.c: the type of every dependency property of Windows.UI.Xaml's classes and
the instance getter that reads it, from Windows metadata. DependencyObject.GetValue (dependency.c) boxes with it.

Usage: xaml-dp-types-gen.py WINDOWS.WINMD > dp_types_gen.c
"""
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winmd2idl import Metadata, WinRT, attr_string   # noqa: E402

# the values Windows gives attached properties nothing has set, where they aren't zero, and the strings that are empty
# and not null
DEFAULTS = {('AutomationProperties', 'AccessibilityView'): 2, ('AutomationProperties', 'PositionInSet'): -1,
            ('AutomationProperties', 'SizeOfSet'): -1, ('AutomationProperties', 'Level'): -1,
            ('AutomationProperties', 'IsDataValidForForm'): 1, ('AutomationProperties', 'Name'): 1,
            ('Grid', 'RowSpan'): 1, ('Grid', 'ColumnSpan'): 1,
            ('VariableSizedWrapGrid', 'RowSpan'): 1, ('VariableSizedWrapGrid', 'ColumnSpan'): 1,
            ('ScrollViewer', 'VerticalScrollBarVisibility'): 3, ('ScrollViewer', 'IsHorizontalRailEnabled'): 1,
            ('ScrollViewer', 'IsVerticalRailEnabled'): 1, ('ScrollViewer', 'IsHorizontalScrollChainingEnabled'): 1,
            ('ScrollViewer', 'IsVerticalScrollChainingEnabled'): 1, ('ScrollViewer', 'IsZoomChainingEnabled'): 1,
            ('ScrollViewer', 'IsScrollInertiaEnabled'): 1, ('ScrollViewer', 'IsZoomInertiaEnabled'): 1,
            ('ScrollViewer', 'HorizontalScrollMode'): 1, ('ScrollViewer', 'VerticalScrollMode'): 1,
            ('ScrollViewer', 'ZoomMode'): 1, ('ScrollViewer', 'BringIntoViewOnFocusChange'): 1,
            ('ToolTipService', 'Placement'): 10, ('VirtualizingStackPanel', 'VirtualizationMode'): 1,
            ('Typography', 'StandardLigatures'): 1, ('Typography', 'ContextualLigatures'): 1,
            ('Typography', 'ContextualAlternates'): 1, ('Typography', 'Kerning'): 1,
            ('FrameworkElement', 'Name'): 1, ('FrameworkElement', 'Language'): 1,
            ('ItemsControl', 'DisplayMemberPath'): 1, ('FontIcon', 'Glyph'): 1, ('FontIconSource', 'Glyph'): 1}

PRIM = {'boolean': 'BOOLEAN', 'BYTE': 'UINT8', 'INT32': 'INT32', 'UINT32': 'UINT32', 'INT64': 'INT64', 'FLOAT': 'SINGLE',
        'DOUBLE': 'DOUBLE', 'HSTRING': 'STRING', 'IInspectable': 'OBJECT'}
FOUNDATION = {'Point': 'POINT', 'Size': 'SIZE', 'Rect': 'RECT', 'TimeSpan': 'TIMESPAN', 'DateTime': 'DATETIME'}
SIGNATURE = {'boolean': 'b1', 'BYTE': 'u1', 'INT32': 'i4', 'UINT32': 'u4', 'INT64': 'i8', 'FLOAT': 'f4', 'DOUBLE': 'f8',
             'UINT16': 'u2', 'INT16': 'i2', 'HSTRING': 'string'}


# the IReference<T> of a time and a date
REFERENCES = {'Windows.Foundation.TimeSpan': '604d0c4c-91de-5c2a-935f-362f13eaf800',
              'Windows.Foundation.DateTime': '5541d8a7-497c-5aa4-86fc-7713adbf2a2c'}

class Types:
    def __init__(self, winmd):
        self.w = WinRT(Metadata(winmd))
        self.constants = {}   # of the enumerations' members, by field

    def attribute_types(self, index, attribute):
        out = []
        for value in self.w.attr((0x02, index + 1), attribute):
            try: name = attr_string(value, 2)[0]
            except Exception: continue
            if name in self.w.types: out.append(self.w.types[name])
        return out

    def signature(self, t):
        if t.kind == 'prim': return SIGNATURE[t.name]
        index = self.w.types[t.name]
        if self.w.kind(index) == 'enum':
            flags = self.w.attrs and any(n == 'System.FlagsAttribute' for n, _, _ in self.w.attrs[(0x02, index + 1)])
            return 'enum(%s;%s)' % (t.name, 'u4' if flags else 'i4')
        return 'struct(%s;%s)' % (t.name, ';'.join(self.signature(f) for flags, _, f, _ in self.w.fields(index) if not flags & 0x10))

    def size(self, t):
        if t.kind == 'prim': return {'boolean': 1, 'BYTE': 1, 'UINT16': 2, 'INT16': 2, 'INT32': 4, 'UINT32': 4, 'FLOAT': 4}.get(t.name, 8)
        index = self.w.types[t.name]
        if self.w.kind(index) == 'enum': return 4
        total = align = 0
        for flags, _, field, _ in self.w.fields(index):
            if flags & 0x10: continue
            size = self.size(field)
            step = min(size, 8) if field.kind == 'prim' or size <= 4 else 8
            total, align = (total + step - 1) // step * step + size, max(align, step)
        return (total + align - 1) // align * align

    def kind(self, t):
        """(kind, type name or signature, size)"""
        if t.kind == 'generic': return 'OBJECT', None, 8
        if t.kind == 'prim': return (PRIM[t.name], None, self.size(t)) if t.name in PRIM else None
        if t.name not in self.w.types or t.name == 'Windows.UI.Xaml.Interop.TypeName': return None
        k = self.w.kind(self.w.types[t.name])
        if k in ('runtimeclass', 'interface', 'delegate'): return 'OBJECT', None, 8
        if k == 'enum': return 'ENUM', t.name, 4
        if t.name.startswith('Windows.Foundation.') and t.name[19:] in FOUNDATION: return FOUNDATION[t.name[19:]], None, self.size(t)
        return 'STRUCT', self.signature(t), self.size(t)

    def object_iid(self, t):
        """the interface a setter takes an object as, or None"""
        if t.kind == 'generic' and 'IReference' in t.name:
            return REFERENCES.get(t.args[0].name)
        if t.kind != 'named' or t.name not in self.w.types: return None
        index = self.w.types[t.name]
        kind = self.w.kind(index)
        if kind == 'runtimeclass':
            for ref, parent in self.w.ifaces[index]:
                if self.w.attr(parent, 'DefaultAttribute'):
                    d = self.w.typespec(ref)
                    return self.w.guid(self.w.types[d.name]) if d.kind == 'named' else None
            return None
        return self.w.guid(index) if kind == 'interface' else None

    def enum_values(self, name):
        """(name, value) of each member, in the order of the names"""
        if not self.constants:
            self.constants = {parent: struct.unpack('<i' if (typ & 0xff) == 0x08 else '<I', value[:4])[0]
                              for typ, parent, value in self.w.md.tables.get(0x0B, []) if (typ & 0xff) in (0x08, 0x09)}
        return sorted((f[1], self.constants[0x04, f[3]]) for f in self.w.fields(self.w.types[name]) if f[0] & 0x10 and f[0] & 0x40)

    def rows(self):
        out = {}
        for name, index in self.w.types.items():
            if not name.startswith('Windows.UI.Xaml.') or self.w.kind(index) != 'runtimeclass': continue
            owner = name.split('.')[-1]
            statics = self.attribute_types(index, 'StaticAttribute')
            instance = [self.w.typespec(i) for i, _ in self.w.ifaces[index]]
            instance = [self.w.types[t.name] for t in instance if t.kind == 'named' and t.name in self.w.types]
            getters = {m['name'][4:]: (self.w.guid(i), 6 + slot, m['ret']) for i in instance
                       for slot, m in enumerate(self.w.methods(i)) if m['name'].startswith('get_') and not m['args']}
            setters = {m['name'][4:]: 6 + slot for i in instance
                       for slot, m in enumerate(self.w.methods(i)) if m['name'].startswith('put_')}
            attached = {m['name'][3:]: (None, 0, m['ret']) for i in statics for m in self.w.methods(i)
                        if m['name'].startswith('Get') and len(m['args']) == 1}
            for i in statics:
                for m in self.w.methods(i):
                    if not m['name'].startswith('get_') or not m['name'].endswith('Property'): continue
                    prop = m['name'][4:-8]
                    found = getters.get(prop) or attached.get(prop)
                    if found and self.kind(found[2]):
                        put = setters.get(prop, 0) if prop in getters else 0
                        out[owner, prop] = found[:2] + self.kind(found[2]) + (put, self.object_iid(found[2]) if put else None)
        return out


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    types = Types(sys.argv[1])
    rows = types.rows()
    for key in DEFAULTS:
        if key not in rows: sys.exit('no property %s.%s' % key)
    print('/* Generated by scripts/xaml-dp-types-gen.py from Windows metadata: do not edit, run the script again.\n'
          ' *\n * The dependency properties of Windows.UI.Xaml\'s classes, sorted by class and name. */\n\n#include "private.h"\n')
    ids = sorted({r[0] for r in rows.values() if r[0]} | {r[6] for r in rows.values() if r[6]})
    print('static const GUID iids[] =\n{')
    for g in ids:
        a, b, c, d, e = g.split('-')
        rest = d + e
        print('    {0x%s,0x%s,0x%s,{%s}},' % (a, b, c, ','.join('0x' + rest[i:i + 2] for i in range(0, 16, 2))))
    print('};\n')
    enums = sorted({r[3] for r in rows.values() if r[2] == 'ENUM'})
    for i, name in enumerate(enums):
        print('static const struct dp_enum_value enum%d[] = /* %s */\n{' % (i, name))
        for member, value in types.enum_values(name): print('    { L"%s", %d },' % (member, value))
        print('    { NULL, 0 }\n};')
    print('\nstatic const struct dp_type types[] =\n{')
    for (owner, prop), (iid, slot, kind, text, size, put, object_iid) in sorted(rows.items()):
        print('    { L"%s", L"%s", %s, %d, DP_%s, %d, %d, %s, %d, %s, %s },' % (
            owner, prop, '&iids[%d]' % ids.index(iid) if iid else 'NULL', slot, kind, size, DEFAULTS.get((owner, prop), 0),
            '"%s"' % text if text else 'NULL', put, '&iids[%d]' % ids.index(object_iid) if object_iid else 'NULL',
            'enum%d' % enums.index(text) if kind == 'ENUM' else 'NULL'))
    print('''};

/* the type of a class's property (the class without its namespace), or NULL */
const struct dp_type *dp_type_find( const WCHAR *owner, const WCHAR *name )
{
    int min = 0, max = ARRAY_SIZE(types) - 1;

    while (min <= max)
    {
        int mid = (min + max) / 2, cmp = wcscmp( owner, types[mid].owner );
        if (!cmp) cmp = wcscmp( name, types[mid].name );
        if (!cmp) return &types[mid];
        if (cmp < 0) max = mid - 1;
        else min = mid + 1;
    }
    return NULL;
}

/* the first of the properties of this name, of any class, from the one after previous (NULL to start) */
const struct dp_type *dp_type_next( const struct dp_type *previous, const WCHAR *name )
{
    const struct dp_type *type;

    for (type = previous ? previous + 1 : types; type < types + ARRAY_SIZE(types); type++)
        if (!wcscmp( type->name, name )) return type;
    return NULL;
}''')


if __name__ == '__main__':
    main()
