// What a text box is for (a number, an address, ...), by which the phone picks its on-screen keyboard. Apps make them in
// code as well as in XAML: FIFA 14's keyboard adds its name to InputScope.Names as the game starts.
using System.Collections;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;

namespace System.Windows.Input
{
    public sealed partial class InputScope : DependencyObject
    {
        readonly List<InputScopeName> names = new List<InputScopeName>();
        public InputScope() { }
        public IList Names => names;
    }

    public sealed partial class InputScopeName : DependencyObject
    {
        InputScopeNameValue value;
        public InputScopeName() { }
        public InputScopeNameValue NameValue
        {
            get => value;
            set
            {
                if (!Enum.IsDefined(typeof(InputScopeNameValue), value)) throw new ArgumentException("value");
                this.value = value;
            }
        }
        internal static InputScopeName Parse(string name) =>
            new InputScopeName { NameValue = (InputScopeNameValue)Enum.Parse(typeof(InputScopeNameValue), name.Trim(), true) };
    }

    public partial class InputScopeConverter : TypeConverter
    {
        public InputScopeConverter() { }
        public override bool CanConvertFrom(ITypeDescriptorContext context, Type sourceType) => sourceType == typeof(string);
        public override bool CanConvertTo(ITypeDescriptorContext context, Type destinationType) => destinationType == typeof(string);
        public override object ConvertFrom(ITypeDescriptorContext context, CultureInfo culture, object source)
        {
            var scope = new InputScope();
            if (source is string name && name.Trim().Length > 0) scope.Names.Add(InputScopeName.Parse(name));
            return scope;
        }
        public override object ConvertTo(ITypeDescriptorContext context, CultureInfo culture, object value, Type destinationType)
        {
            if (destinationType == typeof(string) && value is InputScope scope)
                return scope.Names.Count > 0 ? ((InputScopeName)scope.Names[0]).NameValue.ToString() : "";
            return base.ConvertTo(context, culture, value, destinationType);
        }
    }

    public partial class InputScopeNameConverter : TypeConverter
    {
        public InputScopeNameConverter() { }
        public override bool CanConvertFrom(ITypeDescriptorContext context, Type sourceType) => sourceType == typeof(string);
        public override bool CanConvertTo(ITypeDescriptorContext context, Type destinationType) => destinationType == typeof(string);
        public override object ConvertFrom(ITypeDescriptorContext context, CultureInfo culture, object source) =>
            source is string name ? InputScopeName.Parse(name) : base.ConvertFrom(context, culture, source);
        public override object ConvertTo(ITypeDescriptorContext context, CultureInfo culture, object value, Type destinationType) =>
            destinationType == typeof(string) && value is InputScopeName name ? name.NameValue.ToString() : base.ConvertTo(context, culture, value, destinationType);
    }
}
