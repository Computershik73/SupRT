using System;

namespace WhatsApp.Core
{
    /// <summary>Время в том виде, в каком его считает WhatsApp: секунды и миллисекунды Unix.</summary>
    public static class Clock
    {
        private static readonly DateTime Epoch = new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc);

        public static long NowMs
        {
            get { return (long)(DateTime.UtcNow - Epoch).TotalMilliseconds; }
        }

        public static long NowSeconds
        {
            get { return NowMs / 1000; }
        }
    }
}
