using System.Collections.Generic;
using Windows.UI;
using Windows.UI.Xaml.Media;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Цвет кружка с буквами, пока нет аватарки. Выводится из JID — поэтому
    /// один и тот же от запуска к запуску (так же сделано в Lovit-WP).
    /// </summary>
    public static class Palette
    {
        private static readonly Color[] Colors =
        {
            Color.FromArgb(255, 0x1B, 0xA1, 0xE2), Color.FromArgb(255, 0x33, 0x99, 0x33),
            Color.FromArgb(255, 0xE5, 0x14, 0x00), Color.FromArgb(255, 0xF0, 0x96, 0x09),
            Color.FromArgb(255, 0xA2, 0x00, 0xFF), Color.FromArgb(255, 0x00, 0xAB, 0xA9),
            Color.FromArgb(255, 0xD8, 0x00, 0x73), Color.FromArgb(255, 0x8C, 0xBF, 0x26),
            Color.FromArgb(255, 0x6A, 0x00, 0xFF), Color.FromArgb(255, 0xA0, 0x50, 0x00)
        };

        private static readonly Dictionary<int, SolidColorBrush> _brushes = new Dictionary<int, SolidColorBrush>();

        public static Brush For(string jid)
        {
            int hash = 0;
            foreach (char c in jid ?? "") hash = unchecked(hash * 31 + c);
            int index = (hash & 0x7fffffff) % Colors.Length;
            SolidColorBrush brush;
            if (!_brushes.TryGetValue(index, out brush))
            {
                brush = new SolidColorBrush(Colors[index]);
                _brushes[index] = brush;
            }
            return brush;
        }

        /// <summary>Цвет имени отправителя в группе — из того же набора.</summary>
        public static Brush Sender(string jid)
        {
            return For(jid);
        }
    }
}
