// Эталон для tests/qt: функции C#-приложения без WinRT, дословно из
// src/WhatsApp/Ui/Formats.cs (Size, Duration, Phone, Initials),
// Models/ChatItem.cs (OneLine), Ui/MessageText.cs (Plain) и
// Core/WaClient.cs (Uri.EscapeDataString прокси). Их вывод под .NET и есть
// ожидания тестов Qt-версии (tst_formats, tst_markup, tst_waclient).
//
// Запуск: powershell -ExecutionPolicy Bypass -File tests\qt\reference\csref.ps1
// Если C#-код поменяется - поменять и здесь, и в тестах.

using System;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

public static class CsRef
{
    private static readonly CultureInfo Ru = new CultureInfo("ru-RU");
    private static readonly Regex Mono = new Regex("```([\\s\\S]+?)```");
    private static readonly Regex Marks = new Regex(@"(?<![\w*_~`])([*_~`])(?=\S)(.+?)(?<=\S)\1(?![\w*_~`])");

    public static string Plain(string text)
    {
        if (string.IsNullOrEmpty(text)) return "";
        string s = Mono.Replace(text, "$1");
        return Marks.Replace(s, "$2");
    }

    public static string OneLine(string text)
    {
        if (string.IsNullOrEmpty(text)) return text;
        bool any = false;
        foreach (char c in text)
            if (c != ' ' && char.IsWhiteSpace(c)) { any = true; break; }
        if (!any) return text;
        var sb = new StringBuilder(text.Length);
        bool space = false;
        foreach (char c in text)
        {
            bool ws = char.IsWhiteSpace(c);
            if (ws) { if (!space && sb.Length > 0) sb.Append(' '); space = true; }
            else { sb.Append(c); space = false; }
        }
        return sb.ToString().TrimEnd();
    }

    public static string Size(long bytes)
    {
        if (bytes <= 0) return "";
        if (bytes < 1024) return bytes + " Б";
        if (bytes < 1024 * 1024) return (bytes / 1024.0).ToString("0.#", Ru) + " КБ";
        return (bytes / (1024.0 * 1024.0)).ToString("0.#", Ru) + " МБ";
    }

    public static string Duration(long seconds)
    {
        if (seconds < 0) seconds = 0;
        return (seconds / 60) + ":" + (seconds % 60).ToString("00");
    }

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

    public static string Escape(string s) { return Uri.EscapeDataString(s); }

    // Даты - из культуры ru-RU этой системы (у телефона она может быть другой).
    public static string ChatTimeShape(DateTime t) { return t.ToString("ddd", Ru) + " | " + t.ToString("d MMM", Ru).TrimEnd('.') + " | " + t.ToString("d MMMM", Ru); }

    // Вывод: всё вне ASCII - \uXXXX, чтобы не зависеть от кодовой страницы консоли.
    public static string Esc(string s)
    {
        if (s == null) return "<null>";
        var b = new StringBuilder();
        foreach (char c in s)
        {
            if (c < 32 || c > 126) b.Append("\\u").Append(((int)c).ToString("x4"));
            else b.Append(c);
        }
        return b.ToString();
    }
}
