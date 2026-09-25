using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Media.Imaging;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Движущийся WebP — большая часть анимированных стикеров WhatsApp.
    ///
    /// Кадры собирает LovitWebP.dll (демультиплексор libwebp: смешения,
    /// очистки, продолжительности) — по одному и сразу уменьшенными до
    /// размера показа. Поверхность одна на всё время: кадр не создаётся
    /// заново, а перерисовывается, как у LottieAnimation.
    /// </summary>
    public sealed class AnimatedWebP : IStickerAnimation
    {
        private const string Library = "LovitWebP.dll";

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int lovit_webp_is_animated(byte[] data, int size);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr lovit_webp_anim_open(byte[] data, int size, int maxSide,
                                                          out int width, out int height, out int frames, out int loops);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int lovit_webp_anim_next(IntPtr handle, byte[] buffer);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern void lovit_webp_anim_reset(IntPtr handle);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern void lovit_webp_anim_close(IntPtr handle);

        private IntPtr _handle;
        private readonly byte[] _buffer;
        private readonly WriteableBitmap _bitmap;
        private DateTime _due = DateTime.MinValue;

        public ImageSource Picture { get { return _bitmap; } }
        public bool Shown { get; set; }
        public int Width { get; private set; }
        public int Height { get; private set; }
        public int Frames { get; private set; }

        public static bool IsAnimated(byte[] data)
        {
            if (data == null || data.Length < 12) return false;
            try
            {
                return lovit_webp_is_animated(data, data.Length) != 0;
            }
            catch (Exception)
            {
                return false;
            }
        }

        private AnimatedWebP(IntPtr handle, int width, int height, int frames)
        {
            _handle = handle;
            Width = width;
            Height = height;
            Frames = frames;
            _buffer = new byte[width * height * 4];
            _bitmap = new WriteableBitmap(width, height);
        }

        /// <summary>Открыть; null — если это не движущийся WebP. Из потока окна.</summary>
        public static AnimatedWebP Open(byte[] data, int maxSide)
        {
            if (!IsAnimated(data)) return null;
            int w, h, frames, loops;
            IntPtr handle = lovit_webp_anim_open(data, data.Length, maxSide, out w, out h, out frames, out loops);
            if (handle == IntPtr.Zero || w <= 0 || h <= 0) return null;
            var made = new AnimatedWebP(handle, w, h, frames);
            made.Advance();  // первый кадр сразу: пока нет движения, есть картинка
            return made;
        }

        /// <summary>
        /// Показать следующий кадр, если пришло его время. Зовётся часто (по
        /// таймеру StickerPlayer), а работает только когда кадр сменился.
        /// </summary>
        public bool Advance()
        {
            if (_handle == IntPtr.Zero) return false;
            DateTime now = DateTime.UtcNow;
            if (now < _due) return true;

            int hold = lovit_webp_anim_next(_handle, _buffer);
            if (hold == 0)
            {
                // Кадры кончились — стикеры кружатся без конца.
                lovit_webp_anim_reset(_handle);
                hold = lovit_webp_anim_next(_handle, _buffer);
            }
            if (hold < 0) return false;

            _due = (_due == DateTime.MinValue || now - _due > TimeSpan.FromMilliseconds(500) ? now : _due)
                   .AddMilliseconds(hold);

            using (Stream target = _bitmap.PixelBuffer.AsStream())
            {
                target.Seek(0, SeekOrigin.Begin);
                target.Write(_buffer, 0, _buffer.Length);
            }
            _bitmap.Invalidate();
            return true;
        }

        public void Dispose()
        {
            if (_handle == IntPtr.Zero) return;
            lovit_webp_anim_close(_handle);
            _handle = IntPtr.Zero;
        }
    }

    /// <summary>Движущаяся картинка, которую StickerPlayer подгоняет по таймеру.</summary>
    public interface IStickerAnimation : IDisposable
    {
        ImageSource Picture { get; }
        bool Shown { get; set; }
        bool Advance();
    }
}
