using System;
using System.Runtime.InteropServices;
using System.Text;

namespace WhatsApp.Core.Native
{
    /// <summary>
    /// WaCore.dll — ядро клиента: BaileysCPP (сам протокол WhatsApp), своё
    /// хранилище переписки на SQLite и кэш вложений. Всё общение с WhatsApp
    /// идёт через этот плоский C API (native\WaCore\include\wa_core.h).
    ///
    /// Строки туда и обратно — UTF-8. Входные отдаются массивом байтов с нулём
    /// в конце: маршалинг строк по умолчанию на этой платформе — UTF-16 или
    /// системная кодировка, и русские имена превращались бы в вопросы.
    /// Возвращённый буфер принадлежит библиотеке и отдаётся ей же — wa_free.
    ///
    /// Все вызовы могут ждать сети или диска: звать только не из потока окна
    /// (обёртки в WaClient делают это через Task.Run).
    /// </summary>
    internal static class WaCore
    {
        private const string Dll = "WaCore.dll";
        private const CallingConvention Cc = CallingConvention.Cdecl;

        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_free(IntPtr buffer);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_last_error();
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_version();

        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_set_proxy(byte[] host, int port, byte[] user, byte[] password);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_set_proxy_url(byte[] url);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_set_tls_backend(int backend);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_network_info(out int len);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_client_create(byte[] dataDir, byte[] options);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_client_destroy(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_client_start(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_client_stop(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_client_reconnect_now(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_client_logout(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_client_is_registered(IntPtr client);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_request_pairing_code(IntPtr client, byte[] phone, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_next_event(IntPtr client, int timeoutMs, out int len);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_chats(IntPtr client, byte[] query, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_chat(IntPtr client, byte[] jid, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_messages(IntPtr client, byte[] query, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_message(IntPtr client, byte[] chat, byte[] id, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_me(IntPtr client, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_contact(IntPtr client, byte[] jid, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_contacts(IntPtr client, byte[] search, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_get_group(IntPtr client, byte[] jid, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_on_whatsapp(IntPtr client, byte[] phones, out int len);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_send_text(IntPtr client, byte[] request, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_send_media(IntPtr client, byte[] request, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_send_reaction(IntPtr client, byte[] request);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_delete_message(IntPtr client, byte[] request);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_edit_message(IntPtr client, byte[] request);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_forward_messages(IntPtr client, byte[] request);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_mark_read(IntPtr client, byte[] chat);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_send_presence(IntPtr client, byte[] chat, byte[] state);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_subscribe_presence(IntPtr client, byte[] jid);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_modify_chat(IntPtr client, byte[] request);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_fetch_history(IntPtr client, byte[] chat);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_create_group(IntPtr client, byte[] request, out int len);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_download_media(IntPtr client, byte[] chat, byte[] id, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_voice_wav(IntPtr client, byte[] chat, byte[] id, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_voice_encode(byte[] wavPath, byte[] oggPath, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_profile_picture(IntPtr client, byte[] jid, int full, out int len);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_stream_open(IntPtr client, byte[] chat, byte[] id);
        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_stream_info(IntPtr stream, out int len);
        [DllImport(Dll, CallingConvention = Cc)] public static extern int wa_stream_read(IntPtr stream, long offset, byte[] buffer, int count);
        [DllImport(Dll, CallingConvention = Cc)] public static extern void wa_stream_close(IntPtr stream);

        [DllImport(Dll, CallingConvention = Cc)] public static extern IntPtr wa_qr_encode(byte[] text, out int size);

        // ------------------------------------------------------------ помощники

        /// <summary>Строка в UTF-8 с нулём в конце — так её ждёт ядро.</summary>
        public static byte[] U(string text)
        {
            byte[] body = Encoding.UTF8.GetBytes(text ?? "");
            var zero = new byte[body.Length + 1];
            Buffer.BlockCopy(body, 0, zero, 0, body.Length);
            return zero;
        }

        /// <summary>Забрать строку, отданную ядром, и вернуть ему буфер.</summary>
        public static string Take(IntPtr buffer, int len)
        {
            if (buffer == IntPtr.Zero) return null;
            try
            {
                if (len <= 0) return "";
                var bytes = new byte[len];
                Marshal.Copy(buffer, bytes, 0, len);
                return Encoding.UTF8.GetString(bytes, 0, len);
            }
            finally
            {
                wa_free(buffer);
            }
        }

        /// <summary>Строка с нулём в конце, которой ядро владеет само.</summary>
        public static string Peek(IntPtr text)
        {
            if (text == IntPtr.Zero) return "";
            int len = 0;
            while (Marshal.ReadByte(text, len) != 0) len++;
            if (len == 0) return "";
            var bytes = new byte[len];
            Marshal.Copy(text, bytes, 0, len);
            return Encoding.UTF8.GetString(bytes, 0, len);
        }

        public static string LastError()
        {
            return Peek(wa_last_error());
        }
    }

    /// <summary>Отказ ядра: текст берётся из wa_last_error.</summary>
    public sealed class WaException : Exception
    {
        public WaException(string message) : base(string.IsNullOrEmpty(message) ? "неизвестная ошибка" : message)
        {
        }

        /// <summary>Нет соединения — самая частая и самая безобидная причина.</summary>
        public bool NotConnected
        {
            get { return Message.Contains("not connected"); }
        }
    }
}
