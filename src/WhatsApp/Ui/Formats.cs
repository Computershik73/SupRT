using System;
using System.Collections.Generic;
using System.Globalization;
using Windows.Data.Json;
using WhatsApp.Core;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Как числа, даты и служебные события выглядят на экране — по-русски,
    /// как в «Сообщениях» самой Windows Phone: «вчера», «пн», «5 мая».
    /// </summary>
    public static class Formats
    {
        private static readonly CultureInfo Ru = new CultureInfo("ru-RU");

        public static DateTime FromUnix(long seconds)
        {
            return new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc).AddSeconds(seconds).ToLocalTime();
        }

        /// <summary>Время в списке чатов: сегодня — часы, вчера — «вчера», неделя — день.</summary>
        public static string ChatTime(long seconds)
        {
            if (seconds <= 0) return "";
            DateTime t = FromUnix(seconds);
            DateTime today = DateTime.Today;
            if (t.Date == today) return t.ToString("HH:mm", Ru);
            if (t.Date == today.AddDays(-1)) return "вчера";
            if (t.Date > today.AddDays(-7)) return t.ToString("ddd", Ru);
            if (t.Year == today.Year) return t.ToString("d MMM", Ru).TrimEnd('.');
            return t.ToString("dd.MM.yy", Ru);
        }

        public static string MessageTime(long seconds)
        {
            return seconds > 0 ? FromUnix(seconds).ToString("HH:mm", Ru) : "";
        }

        /// <summary>Разделитель дней в переписке.</summary>
        public static string DayHeader(DateTime day)
        {
            DateTime today = DateTime.Today;
            if (day == today) return "сегодня";
            if (day == today.AddDays(-1)) return "вчера";
            if (day.Year == today.Year) return day.ToString("d MMMM", Ru);
            return day.ToString("d MMMM yyyy", Ru);
        }

        /// <summary>«был(а) в сети в 12:30», «… вчера в 12:30», «… 5 мая».</summary>
        public static string LastSeen(long seconds)
        {
            if (seconds <= 0) return "не в сети";
            DateTime t = FromUnix(seconds);
            DateTime today = DateTime.Today;
            if (t.Date == today) return "был(а) в " + t.ToString("HH:mm", Ru);
            if (t.Date == today.AddDays(-1)) return "был(а) вчера в " + t.ToString("HH:mm", Ru);
            return "был(а) " + t.ToString("d MMMM", Ru);
        }

        public static string Duration(long seconds)
        {
            if (seconds < 0) seconds = 0;
            return (seconds / 60) + ":" + (seconds % 60).ToString("00");
        }

        public static string Size(long bytes)
        {
            if (bytes <= 0) return "";
            if (bytes < 1024) return bytes + " Б";
            if (bytes < 1024 * 1024) return (bytes / 1024.0).ToString("0.#", Ru) + " КБ";
            return (bytes / (1024.0 * 1024.0)).ToString("0.#", Ru) + " МБ";
        }

        /// <summary>«79001234567@s.whatsapp.net» → «+7 900 123-45-67».</summary>
        public static string Phone(string jid)
        {
            if (string.IsNullOrEmpty(jid)) return "";
            int at = jid.IndexOf('@');
            string user = at >= 0 ? jid.Substring(0, at) : jid;
            int colon = user.IndexOf(':');
            if (colon >= 0) user = user.Substring(0, colon);
            if (at >= 0 && !jid.EndsWith("@s.whatsapp.net")) return user;
            if (user.Length == 11 && user[0] == '7')
                return "+7 " + user.Substring(1, 3) + " " + user.Substring(4, 3) + "-" + user.Substring(7, 2) + "-" + user.Substring(9, 2);
            return "+" + user;
        }

        /// <summary>Первые буквы имени — для кружка, пока нет аватарки.</summary>
        public static string Initials(string title)
        {
            if (string.IsNullOrWhiteSpace(title)) return "?";
            string[] words = title.Trim().Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            string first = TextElement(words[0]);
            if (first == "+") return "#";
            if (words.Length > 1 && char.IsLetter(words[1], 0)) return (first + TextElement(words[1])).ToUpper();
            return first.ToUpper();
        }

        private static string TextElement(string word)
        {
            if (string.IsNullOrEmpty(word)) return "";
            return char.IsSurrogate(word, 0) && word.Length > 1 ? word.Substring(0, 2) : word.Substring(0, 1);
        }

        /// <summary>
        /// Текст служебного сообщения («Иван добавил Петра»). Имена берутся из
        /// того, что известно о собеседниках (Names), иначе — номер.
        /// </summary>
        public static string System(JsonObject extra, string actor)
        {
            int stub = extra != null ? (int)extra.Num("stub") : 0;
            var p = new List<string>();
            if (extra != null)
            {
                foreach (IJsonValue v in extra.Arr("params"))
                {
                    if (v.ValueType == JsonValueType.String) p.Add(v.GetString());
                }
            }
            string who = string.IsNullOrEmpty(actor) ? "Кто-то" : Names.Get(actor);
            string first = p.Count > 0 ? p[0] : "";
            string target = p.Count > 0 ? string.Join(", ", ParticipantNames(p)) : "участника";

            switch (stub)
            {
                case 1: return "Сообщение удалено";
                case 20: return who + " создал(а) группу «" + first + "»";
                case 21: return who + " сменил(а) название на «" + first + "»";
                case 22: return who + " сменил(а) фото группы";
                case 23: return who + " сбросил(а) ссылку-приглашение";
                case 24: return who + " сменил(а) описание группы";
                case 25: return first == "on" ? "Изменять сведения группы могут только админы"
                                              : "Изменять сведения группы могут все участники";
                case 26: return first == "on" ? "Писать в группу могут только админы"
                                              : "Писать в группу могут все участники";
                case 27: return who + " добавил(а) " + target;
                case 28: return who + " удалил(а) " + target;
                case 29: return target + " теперь админ";
                case 30: return target + " больше не админ";
                case 31: return target + " присоединился(ась) по ссылке";
                case 32: return target + " вышел(ла)";
                case 33: return target + " сменил(а) номер";
                case 38: return "Код безопасности " + who + " изменился";
                case 39: return "Сообщения защищены сквозным шифрованием";
                case 40: return "Пропущенный звонок";
                case 41: return "Пропущенный видеозвонок";
                case 45: return "Пропущенный групповой звонок";
                case 46: return "Пропущенный групповой видеозвонок";
                case 72:
                case 69:
                    return "Изменены настройки исчезающих сообщений";
                case 140: return target + " присоединился(ась)";
                case 142: return who + " создал(а) сообщество";
                default: return "Служебное событие (" + stub + ")";
            }
        }

        /// <summary>Параметры бывают JID, а бывают JSON участника (Baileys 7).</summary>
        private static IEnumerable<string> ParticipantNames(List<string> ps)
        {
            foreach (string raw in ps)
            {
                string jid = raw;
                if (raw.StartsWith("{"))
                {
                    JsonObject o = Json.Parse(raw);
                    if (o != null) jid = o.Has("phoneNumber") ? o.Str("phoneNumber") : o.Str("id");
                }
                yield return Names.Get(jid);
            }
        }
    }

    /// <summary>
    /// Имена собеседников, известные приложению: из списка чатов и составов
    /// групп. Нужны там, где у ядра спрашивать поздно — в строке, которую
    /// рисуют прямо сейчас.
    /// </summary>
    public static class Names
    {
        private static readonly Dictionary<string, string> _names = new Dictionary<string, string>();

        public static void Remember(string jid, string name)
        {
            if (string.IsNullOrEmpty(jid) || string.IsNullOrEmpty(name)) return;
            if (name.StartsWith("+")) return;  // номер, а не имя
            _names[jid] = name;
        }

        public static string Get(string jid)
        {
            if (string.IsNullOrEmpty(jid)) return "";
            string name;
            if (_names.TryGetValue(jid, out name)) return name;
            JsonObject me = WaClient.Current.Me;
            if (me != null && (me.Str("jid") == jid || me.Str("lid") == jid)) return "Вы";
            return Formats.Phone(jid);
        }
    }
}
