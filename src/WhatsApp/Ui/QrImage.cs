using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using Windows.UI.Xaml.Media.Imaging;
using WhatsApp.Core.Native;

namespace WhatsApp.Ui
{
    /// <summary>
    /// QR-код входа. Модули считает ядро (qrcodegen из BaileysCPP), здесь они
    /// только раскладываются в картинку: чёрное на белом, с полями в четыре
    /// модуля — без полей телефон код не находит.
    /// </summary>
    public static class QrImage
    {
        public static WriteableBitmap Render(string text, int modulePixels)
        {
            int size;
            IntPtr modules = WaCore.wa_qr_encode(WaCore.U(text), out size);
            if (modules == IntPtr.Zero || size <= 0) return null;

            var bits = new byte[size * size];
            Marshal.Copy(modules, bits, 0, bits.Length);
            WaCore.wa_free(modules);

            const int border = 4;
            int side = (size + border * 2) * modulePixels;
            var pixels = new byte[side * side * 4];
            for (int y = 0; y < side; y++)
            {
                int my = y / modulePixels - border;
                for (int x = 0; x < side; x++)
                {
                    int mx = x / modulePixels - border;
                    bool dark = mx >= 0 && my >= 0 && mx < size && my < size && bits[my * size + mx] != 0;
                    byte v = dark ? (byte)0 : (byte)255;
                    int o = (y * side + x) * 4;
                    pixels[o] = v;
                    pixels[o + 1] = v;
                    pixels[o + 2] = v;
                    pixels[o + 3] = 255;
                }
            }

            var bitmap = new WriteableBitmap(side, side);
            using (Stream stream = bitmap.PixelBuffer.AsStream())
            {
                stream.Write(pixels, 0, pixels.Length);
            }
            bitmap.Invalidate();
            return bitmap;
        }
    }
}
