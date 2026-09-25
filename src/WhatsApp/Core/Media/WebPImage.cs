using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Windows.UI.Xaml.Media.Imaging;
using WhatsApp.Core;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Взято из Lovit-WP (Lovit/Core/Media/WebPImage.cs). В WhatsApp WebP —
    /// это стикеры (обычные и движущиеся, см. AnimatedWebP) и часть превью.
    ///
    /// Разбор WebP через LovitWebP.dll.
    ///
    /// CDN мессенджера MAX отдаёт изображения только в WebP: и аватарки,
    /// и фотографии, и стикеры. Windows Phone 8.1 такого формата не знает
    /// вовсе — ни BitmapDecoder, ни BitmapImage его не открывают, и без
    /// своего разбора в приложении не было бы видно ни одного лица.
    /// </summary>
    public static class WebPImage
    {
        private const string Library = "LovitWebP.dll";

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int lovit_webp_is_webp(byte[] data, int size);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr lovit_webp_decode(byte[] data, int size,
                                                       out int width, out int height);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr lovit_webp_decode_scaled(byte[] data, int size, int maxSide,
                                                              out int width, out int height);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern void lovit_webp_free(IntPtr pixels);

        private static bool? _available;

        /// <summary>Есть ли разбор в этой сборке: библиотека собрана не для всех.</summary>
        public static bool IsAvailable
        {
            get
            {
                if (_available.HasValue) return _available.Value;

                try
                {
                    _available = lovit_webp_is_webp(new byte[12], 12) == 0;
                }
                catch (Exception)
                {
                    _available = false;
                }

                return _available.Value;
            }
        }

        public static bool IsWebP(byte[] data)
        {
            if (data == null || data.Length < 12) return false;
            if (!IsAvailable) return false;

            return lovit_webp_is_webp(data, data.Length) != 0;
        }

        /// <summary>
        /// Пиксели BGRA с домноженной прозрачностью — в том виде, в каком их
        /// ждёт WriteableBitmap. Ноль вместо картинки означает, что разобрать
        /// не вышло.
        /// </summary>
        public static Pixels Decode(byte[] data)
        {
            return Decode(data, 0);
        }

        /// <summary>
        /// То же, но не крупнее `maxSide` по большей стороне. Ноль означает
        /// «как есть».
        ///
        /// Уменьшение здесь не про качество, а про то, что картинку негде
        /// показать целиком. Аватарка в списке занимает семьдесят две точки,
        /// а приходит с CDN в полторы тысячи: разобранная, она весит восемь
        /// мегабайт вместо ста килобайт. Сорок чатов — и приложение уже за
        /// пределом, отведённым ему телефоном. Уменьшаем до того размера, в
        /// котором её и покажут: меньше показанного не берём никогда, так
        /// что на глаз разницы нет.
        /// </summary>
        public static Pixels Decode(byte[] data, int maxSide)
        {
            if (!IsWebP(data)) return null;

            int width;
            int height;

            // Уменьшением занята сама библиотека: она делает это по ходу
            // разбора, и полной картинки не появляется ни мгновения. Наше
            // прежнее уменьшение работало уже по готовой — то есть после
            // того, как восемь мегабайт уже развернулись в памяти, и от
            // самой дорогой части не спасало.
            IntPtr buffer = lovit_webp_decode_scaled(data, data.Length, maxSide,
                                                     out width, out height);

            if (buffer == IntPtr.Zero || width <= 0 || height <= 0) return null;

            try
            {
                return Whole(buffer, width, height);
            }
            finally
            {
                // Освобождать своим способом нельзя: libwebp выделяет буфер
                // собственным распределителем.
                lovit_webp_free(buffer);
            }
        }

        private static Pixels Whole(IntPtr buffer, int width, int height)
        {
            var bytes = new byte[width * height * 4];
            Marshal.Copy(buffer, bytes, 0, bytes.Length);

            return new Pixels { Width = width, Height = height, Bgra = bytes };
        }

        public class Pixels
        {
            public int Width { get; set; }
            public int Height { get; set; }
            public byte[] Bgra { get; set; }
        }

        /// <summary>
        /// Картинка для показа. Зовётся с потока разметки: WriteableBitmap —
        /// объект зависимостей, и создать его в рабочем потоке нельзя.
        /// </summary>
        public static async Task<WriteableBitmap> ToBitmapAsync(Pixels pixels)
        {
            if (pixels == null) return null;

            var bitmap = new WriteableBitmap(pixels.Width, pixels.Height);

            using (Stream stream = bitmap.PixelBuffer.AsStream())
            {
                await stream.WriteAsync(pixels.Bgra, 0, pixels.Bgra.Length);
            }

            bitmap.Invalidate();
            return bitmap;
        }
    }
}
