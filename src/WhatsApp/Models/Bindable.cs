using System.ComponentModel;
using System.Runtime.CompilerServices;

namespace WhatsApp.Models
{
    /// <summary>Основа моделей для привязки: сообщает разметке о переменах.</summary>
    public abstract class Bindable : INotifyPropertyChanged
    {
        public event PropertyChangedEventHandler PropertyChanged;

        protected bool Set<T>(ref T field, T value, [CallerMemberName] string name = null)
        {
            if (Equals(field, value)) return false;
            field = value;
            Changed(name);
            return true;
        }

        protected void Changed([CallerMemberName] string name = null)
        {
            PropertyChangedEventHandler handler = PropertyChanged;
            if (handler != null) handler(this, new PropertyChangedEventArgs(name));
        }
    }
}
