using System;
using System.Collections.Generic;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading;
using System.Threading.Tasks;
using Windows.Storage;
using Windows.Storage.Streams;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Media.Imaging;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Картинки для показа: аватарки, фотографии, превью, стикеры.
    ///
    /// Правила — из Lovit-WP (ImageCache.cs), выученные на том же телефоне:
    ///
    ///   * разбирать сразу в том размере, в каком покажут: фотография
    ///     1080×1920 разобранной весит восемь мегабайт, а в пузыре занимает
    ///     четыреста точек — полтора десятка таких, и приложение закрывают;
    ///   * предел памяти считать байтами, а не штуками;
    ///   * разбирать по одной за раз — всплеск от десятка разом (список
    ///     открывается весь сразу) и убивал приложение;
    ///   * при нехватке памяти отдавать половину кэша немедленно.
    ///
    /// Всё — из потока окна: картинки XAML создаются только там.
    /// </summary>
    public static class ImageLoader
    {
        private const long MemoryLimit = 24L * 1024 * 1024;

        private static readonly Dictionary<string, Entry> _cache = new Dictionary<string, Entry>();
        private static readonly LinkedList<string> _order = new LinkedList<string>();
        private static readonly SemaphoreSlim _decoding = new SemaphoreSlim(1);
        private static long _bytes;

        private sealed class Entry
        {
            public ImageSource Image;
            public long Bytes;
            public LinkedListNode<string> Node;
        }

        /// <summary>Картинка из файла, не крупнее maxSide по большей стороне.</summary>
        public static async Task<ImageSource> FromFileAsync(string path, int maxSide)
        {
            if (string.IsNullOrEmpty(path)) return null;
            string key = path + "|" + maxSide;
            ImageSource hit = Lookup(key);
            if (hit != null) return hit;

            byte[] data;
            try
            {
                StorageFile file = await StorageFile.GetFileFromPathAsync(path);
                IBuffer buffer = await FileIO.ReadBufferAsync(file);
                data = buffer.ToArray();
            }
            catch (Exception error)
            {
                Log.Write("img", "не прочитать " + path + ": " + error.Message);
                return null;
            }

            ImageSource made = await DecodeAsync(data, maxSide);
            if (made != null) Store(key, made, (long)maxSide * maxSide * 4);
            return made;
        }

        /// <summary>
        /// Картинка из байтов — превью, пришедшие прямо в сообщении. Их не
        /// кэшируем: они крошечные и живут в самом сообщении.
        /// </summary>
        public static Task<ImageSource> FromBytesAsync(byte[] data, int maxSide)
        {
            return DecodeAsync(data, maxSide);
        }

        private static async Task<ImageSource> DecodeAsync(byte[] data, int maxSide)
        {
            if (data == null || data.Length == 0) return null;

            await _decoding.WaitAsync();
            try
            {
                if (WebPImage.IsWebP(data))
                {
                    WebPImage.Pixels pixels = await Task.Run(() => WebPImage.Decode(data, maxSide));
                    return await WebPImage.ToBitmapAsync(pixels);
                }

                var image = new BitmapImage();
                if (maxSide > 0) image.DecodePixelWidth = maxSide;
                using (var stream = new InMemoryRandomAccessStream())
                {
                    await stream.WriteAsync(data.AsBuffer());
                    stream.Seek(0);
                    await image.SetSourceAsync(stream);
                }
                return image;
            }
            catch (Exception error)
            {
                Log.Write("img", "не разобрать картинку (" + data.Length + " байт): " + error.Message);
                return null;
            }
            finally
            {
                _decoding.Release();
            }
        }

        private static ImageSource Lookup(string key)
        {
            Entry e;
            if (!_cache.TryGetValue(key, out e)) return null;
            _order.Remove(e.Node);
            _order.AddFirst(e.Node);
            return e.Image;
        }

        private static void Store(string key, ImageSource image, long bytes)
        {
            Entry old;
            if (_cache.TryGetValue(key, out old))
            {
                _order.Remove(old.Node);
                _bytes -= old.Bytes;
            }
            var e = new Entry { Image = image, Bytes = bytes, Node = _order.AddFirst(key) };
            _cache[key] = e;
            _bytes += bytes;
            while (_bytes > MemoryLimit && _order.Count > 1) Evict();
        }

        private static void Evict()
        {
            LinkedListNode<string> last = _order.Last;
            if (last == null) return;
            _order.RemoveLast();
            Entry e;
            if (_cache.TryGetValue(last.Value, out e))
            {
                _bytes -= e.Bytes;
                _cache.Remove(last.Value);
            }
        }

        /// <summary>Забыть картинку файла (аватарка сменилась).</summary>
        public static void Forget(string path)
        {
            if (string.IsNullOrEmpty(path)) return;
            var keys = new List<string>();
            foreach (string k in _cache.Keys)
                if (k.StartsWith(path + "|", StringComparison.Ordinal)) keys.Add(k);
            foreach (string k in keys)
            {
                Entry e = _cache[k];
                _order.Remove(e.Node);
                _bytes -= e.Bytes;
                _cache.Remove(k);
            }
        }

        /// <summary>Система сказала, что памяти в обрез: половину — сразу.</summary>
        public static void TrimForMemoryPressure()
        {
            int target = _order.Count / 2;
            while (_order.Count > target) Evict();
            Log.Write("mem", "кэш картинок урезан до " + _order.Count + ", " + (_bytes / 1024) + " КБ");
        }
    }
}
