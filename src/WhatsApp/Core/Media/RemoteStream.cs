using System;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.Foundation;
using Windows.Storage.Streams;
using WhatsApp.Core.Native;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Прослойка между проигрывателем и сетью: снаружи это обычный файл, а
    /// внутри — докачка кусками по мере надобности.
    ///
    /// Взято из Lovit-WP (Lovit/Core/Media/RemoteStream.cs), где куски брались
    /// HTTP-запросами диапазонов к CDN MAX. У WhatsApp вложения зашифрованы
    /// (AES-CBC), поэтому кусок берёт ядро (wa_stream_read): оно само
    /// запрашивает у CDN нужный диапазон вместе с предыдущим блоком — он
    /// служит вектором для расшифровки, — и отдаёт уже открытые байты.
    /// Тем же путём идут TLS (LovitTls) и прокси.
    ///
    /// Зачем вообще так (из Lovit): отдать проигрывателю ссылку нельзя — до
    /// CDN он не доходит своей проверкой сертификатов, а здесь и расшифровать
    /// не смог бы. Качать ролик целиком перед первым кадром — долго, а на
    /// телефоне ещё и негде. Выход — притвориться файлом: проигрыватель сам
    /// просит те отрезки, которые ему нужны, а разбор MP4 остаётся на нём.
    /// Перемотка работает так же — это просто чтение с другого места.
    /// </summary>
    public sealed class RemoteStream : IRandomAccessStream
    {
        /// <summary>
        /// Сколько берём за один раз. Каждый кусок — новое соединение с
        /// рукопожатием, поэтому мелкие куски дороги; слишком крупные же
        /// задерживают начало показа.
        /// </summary>
        private const int Block = 512 * 1024;

        private readonly Source _source;
        private ulong _position;

        /// <summary>Последний взятый кусок: подряд идущие чтения бьют в него.</summary>
        private byte[] _window;
        private ulong _windowAt;

        public string ContentType { get { return _source.Mime; } }

        /// <summary>Открытый в ядре поток — один на все копии.</summary>
        private sealed class Source
        {
            public IntPtr Handle;
            public ulong Size;
            public string Mime;
            public readonly object Lock = new object();
        }

        private RemoteStream(Source source)
        {
            _source = source;
        }

        /// <summary>
        /// Открыть вложение сообщения. Null — если размер неизвестен (тогда
        /// остаётся скачать целиком).
        /// </summary>
        public static async Task<RemoteStream> OpenAsync(string chat, string id)
        {
            return await Task.Run(() =>
            {
                IntPtr handle;
                try
                {
                    handle = WaClient.Current.OpenStream(chat, id);
                }
                catch (WaException error)
                {
                    Log.Write("mem", "поток не открыть: " + error.Message);
                    return null;
                }

                int len;
                JsonObject info = Json.Parse(WaCore.Take(WaCore.wa_stream_info(handle, out len), len));
                var source = new Source
                {
                    Handle = handle,
                    Size = info != null ? (ulong)info.Num("size") : 0,
                    Mime = info != null ? info.Str("mime") : "video/mp4"
                };
                Log.Write("mem", "поток открыт: " + source.Size + " байт, " + source.Mime);
                return new RemoteStream(source);
            });
        }

        /// <summary>Закрыть поток в ядре — один раз, владельцем (страницей видео).</summary>
        public void Close()
        {
            lock (_source.Lock)
            {
                if (_source.Handle == IntPtr.Zero) return;
                WaCore.wa_stream_close(_source.Handle);
                _source.Handle = IntPtr.Zero;
            }
        }

        #region Свойства потока

        public bool CanRead { get { return true; } }
        public bool CanWrite { get { return false; } }
        public ulong Position { get { return _position; } }

        public ulong Size
        {
            get { return _source.Size; }
            set { }
        }

        public void Seek(ulong position)
        {
            _position = position;
        }

        /// <summary>
        /// Проигрыватель вправе читать из нескольких мест сразу. Запас кусков
        /// у каждой копии свой, а поток в ядре общий.
        /// </summary>
        public IRandomAccessStream CloneStream()
        {
            return new RemoteStream(_source) { _position = _position };
        }

        public IInputStream GetInputStreamAt(ulong position)
        {
            IRandomAccessStream copy = CloneStream();
            copy.Seek(position);
            return copy;
        }

        public IOutputStream GetOutputStreamAt(ulong position)
        {
            throw new NotSupportedException("Поток только для чтения.");
        }

        public void Dispose()
        {
            _window = null;
        }

        #endregion

        #region Чтение

        public IAsyncOperationWithProgress<IBuffer, uint> ReadAsync(IBuffer buffer, uint count, InputStreamOptions options)
        {
            return AsyncInfo.Run<IBuffer, uint>(async (token, report) =>
            {
                byte[] data = await PullAsync(_position, count);
                if (data == null) return new byte[0].AsBuffer();
                _position += (ulong)data.Length;
                return data.AsBuffer();
            });
        }

        /// <summary>
        /// Отдать отрезок, при надобности сходив за ним в сеть. Запрошенное
        /// за концом файла обрезается: читать дальше нечего.
        /// </summary>
        private async Task<byte[]> PullAsync(ulong at, uint count)
        {
            if (at >= _source.Size) return new byte[0];

            ulong left = _source.Size - at;
            if (count > left) count = (uint)left;
            if (count == 0) return new byte[0];

            byte[] ready = FromWindow(at, count);
            if (ready != null) return ready;

            // Берём с запасом вперёд: дальше почти наверняка попросят
            // продолжение, и лишнее соединение не понадобится.
            long size = Math.Max(count, (uint)Block);
            if (at + (ulong)size > _source.Size) size = (long)(_source.Size - at);

            byte[] piece = await Task.Run(() =>
            {
                var chunk = new byte[size];
                int got;
                lock (_source.Lock)
                {
                    if (_source.Handle == IntPtr.Zero) return null;
                    got = WaCore.wa_stream_read(_source.Handle, (long)at, chunk, (int)size);
                }
                if (got <= 0)
                {
                    Log.Write("mem", "поток: не дали кусок с " + at + ": " + WaCore.LastError());
                    return null;
                }
                if (got < chunk.Length) Array.Resize(ref chunk, got);
                return chunk;
            });
            if (piece == null) return null;

            _window = piece;
            _windowAt = at;
            return FromWindow(at, count) ?? piece;
        }

        private byte[] FromWindow(ulong at, uint count)
        {
            if (_window == null) return null;

            ulong end = _windowAt + (ulong)_window.Length;
            if (at < _windowAt || at >= end) return null;

            int offset = (int)(at - _windowAt);
            int have = _window.Length - offset;
            int give = (int)Math.Min(count, (uint)have);

            var slice = new byte[give];
            System.Buffer.BlockCopy(_window, offset, slice, 0, give);
            return slice;
        }

        #endregion

        #region Записи нет

        public IAsyncOperationWithProgress<uint, uint> WriteAsync(IBuffer buffer)
        {
            throw new NotSupportedException("Поток только для чтения.");
        }

        public IAsyncOperation<bool> FlushAsync()
        {
            throw new NotSupportedException("Поток только для чтения.");
        }

        #endregion
    }
}
