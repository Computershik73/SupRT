using System;
using System.Collections.Generic;
using Windows.Data.Json;
using Windows.Security.Cryptography;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Models
{
    /// <summary>
    /// Сообщение переписки — то, что ядро отдало JSON-ом (Store::writeMessage),
    /// разложенное по полям. Пузырь (Ui.MessageBubble) строится по нему целиком
    /// заново при каждом Version: сообщений на экране немного, а видов у них
    /// два десятка, и отдельная разметка на каждый вид обошлась бы дороже.
    /// </summary>
    public sealed class MessageItem : Bindable
    {
        private int _version;
        private bool _showDay, _showSender, _playing, _busy;

        public MessageItem(JsonObject o)
        {
            Update(o);
        }

        public void Update(JsonObject o)
        {
            Chat = o.Str("chat");
            Id = o.Str("id");
            FromMe = o.Bool("fromMe");
            Sender = o.Str("sender");
            SenderName = o.Str("senderName");
            if (!string.IsNullOrEmpty(Sender)) Names.Remember(Sender, SenderName);
            Timestamp = o.Num("ts");
            Kind = o.Str("kind");
            Text = o.Str("text");
            Status = (int)o.Num("status");
            Forwarded = o.Bool("forwarded");
            Edited = o.Bool("edited");
            ViewOnce = o.Bool("viewOnce");

            JsonObject q = o.Obj("quoted");
            QuotedId = q != null ? q.Str("id") : null;
            QuotedSenderName = q != null ? (q.Has("senderName") ? q.Str("senderName") : (q.Has("sender") ? Names.Get(q.Str("sender")) : "")) : null;
            QuotedText = q != null ? q.Str("text") : null;
            QuotedKind = q != null ? q.Str("kind") : null;

            JsonObject m = o.Obj("media");
            HasMedia = m != null;
            Mime = m != null ? m.Str("mime") : "";
            Width = m != null ? (int)m.Num("width") : 0;
            Height = m != null ? (int)m.Num("height") : 0;
            Seconds = m != null ? m.Num("seconds") : 0;
            Size = m != null ? m.Num("size") : 0;
            FileName = m != null ? m.Str("fileName") : "";
            Animated = m != null && m.Bool("animated");
            Lottie = m != null && m.Bool("lottie");
            Thumb = m != null && m.Has("thumb") ? FromBase64(m.Str("thumb")) : null;
            Waveform = m != null && m.Has("waveform") ? FromBase64(m.Str("waveform")) : null;
            if (m != null && m.Has("path")) MediaPath = m.Str("path");

            IJsonValue extra;
            Extra = o.TryGetValue("extra", out extra) ? extra : null;

            var reactions = new List<Reaction>();
            foreach (IJsonValue v in o.Arr("reactions"))
            {
                JsonObject r = v.GetObject();
                reactions.Add(new Reaction { Emoji = r.Str("emoji"), Count = (int)r.Num("count"), Mine = r.Bool("mine") });
            }
            Reactions = reactions;

            Version = _version + 1;
        }

        private static byte[] FromBase64(string b64)
        {
            if (string.IsNullOrEmpty(b64)) return null;
            try
            {
                byte[] bytes;
                CryptographicBuffer.CopyToByteArray(CryptographicBuffer.DecodeFromBase64String(b64), out bytes);
                return bytes;
            }
            catch (Exception)
            {
                return null;
            }
        }

        /// <summary>Меняется при каждом обновлении — по нему пузырь перестраивается.</summary>
        public int Version
        {
            get { return _version; }
            private set { Set(ref _version, value); }
        }

        public string Chat { get; private set; }
        public string Id { get; private set; }
        public bool FromMe { get; private set; }
        public string Sender { get; private set; }
        public string SenderName { get; private set; }
        public long Timestamp { get; private set; }
        public DateTime Day { get { return Formats.FromUnix(Timestamp).Date; } }

        /// <summary>text, image, video, gif, ptv, audio, ptt, document, sticker, location, ...</summary>
        public string Kind { get; private set; }
        public string Text { get; private set; }
        public int Status { get; private set; }
        public bool Forwarded { get; private set; }
        public bool Edited { get; private set; }
        public bool ViewOnce { get; private set; }

        public string QuotedId { get; private set; }
        public string QuotedSenderName { get; private set; }
        public string QuotedText { get; private set; }
        public string QuotedKind { get; private set; }

        public bool HasMedia { get; private set; }
        public string Mime { get; private set; }
        public int Width { get; private set; }
        public int Height { get; private set; }
        public long Seconds { get; private set; }
        public long Size { get; private set; }
        public string FileName { get; private set; }
        public bool Animated { get; private set; }
        public bool Lottie { get; private set; }
        public byte[] Thumb { get; private set; }
        public byte[] Waveform { get; private set; }

        /// <summary>Скачанный файл вложения, когда он есть.</summary>
        public string MediaPath { get; set; }

        public IJsonValue Extra { get; private set; }
        public IList<Reaction> Reactions { get; private set; }

        /// <summary>Над сообщением — разделитель дня.</summary>
        public bool ShowDay
        {
            get { return _showDay; }
            set { Set(ref _showDay, value); }
        }

        /// <summary>Имя отправителя над пузырём (группы, первое подряд).</summary>
        public bool ShowSender
        {
            get { return _showSender; }
            set { Set(ref _showSender, value); }
        }

        /// <summary>Голосовое играет прямо сейчас (пузырь меняет значок, не перестраиваясь).</summary>
        public bool Playing
        {
            get { return _playing; }
            set { Set(ref _playing, value); }
        }

        /// <summary>Вложение качается — пузырь показывает ожидание.</summary>
        public bool Busy
        {
            get { return _busy; }
            set { Set(ref _busy, value); }
        }

        public bool IsSystem { get { return Kind == "system"; } }

        public bool CanReply { get { return Kind != "system" && Kind != "deleted"; } }

        public bool CanEdit
        {
            get
            {
                return FromMe && Kind == "text" &&
                       Clock.NowSeconds - Timestamp < 15 * 60;  // WhatsApp разрешает править 15 минут
            }
        }

        public bool CanDeleteForEveryone
        {
            get { return FromMe && Kind != "deleted" && Kind != "system" && Clock.NowSeconds - Timestamp < 2 * 24 * 3600; }
        }

        /// <summary>Галочки: 1 — ждёт, 2 — на сервере, 3 — доставлено, 4–5 — прочитано.</summary>
        public static string TicksFor(int status)
        {
            switch (status)
            {
                case 0: return "!";
                case 1: return "◷";  // часы: ещё не ушло
                case 2: return "✓";
                default: return "✓✓";
            }
        }

        public bool IsRead { get { return Status >= 4; } }

        public sealed class Reaction
        {
            public string Emoji;
            public int Count;
            public bool Mine;
        }
    }
}
