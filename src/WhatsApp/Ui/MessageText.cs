using System;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using Windows.UI.Text;
using Windows.UI.Xaml.Documents;
using Windows.UI.Xaml.Media;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Разметка текста WhatsApp: *жирный*, _курсив_, ~зачёркнутый~,
    /// ```моноширинный``` и `встроенный код`, плюс ссылки.
    ///
    /// В отличие от MAX (отрезки отдельным списком, см. Lovit RichText),
    /// WhatsApp размечает прямо в строке знаками. Знак считается разметкой,
    /// только если стоит на границе слова: «2*3*4» — это арифметика, а не
    /// жирная тройка.
    ///
    /// Зачёркивания среди Inline Windows Phone 8.1 нет вовсе (то же отмечено
    /// в Lovit) — такой текст остаётся обычным, но без тильд.
    /// </summary>
    public static class MessageText
    {
        private static readonly Regex Links = new Regex(
            @"(https?://[^\s<>""]+|www\.[^\s<>""]+\.[^\s<>""]+)", RegexOptions.IgnoreCase);

        private static readonly Regex Mono = new Regex("```([\\s\\S]+?)```");

        private static readonly Regex Marks = new Regex(
            @"(?<![\w*_~`])([*_~`])(?=\S)(.+?)(?<=\S)\1(?![\w*_~`])");

        private static readonly FontFamily MonoFont = new FontFamily("Consolas");

        [Flags]
        private enum Style
        {
            None = 0,
            Bold = 1,
            Italic = 2,
            Strike = 4,
            Mono = 8
        }

        /// <summary>Абзац с разметкой для RichTextBlock.</summary>
        public static Paragraph Build(string text, Brush linkBrush)
        {
            var p = new Paragraph();
            if (string.IsNullOrEmpty(text)) return p;

            // Сначала блоки ```…```: внутри них ничего не размечается.
            int at = 0;
            foreach (Match m in Mono.Matches(text))
            {
                if (m.Index > at) Styled(p, text.Substring(at, m.Index - at), Style.None, linkBrush);
                Add(p, m.Groups[1].Value, Style.Mono);
                at = m.Index + m.Length;
            }
            if (at < text.Length) Styled(p, text.Substring(at), Style.None, linkBrush);
            return p;
        }

        private static void Styled(Paragraph p, string text, Style style, Brush linkBrush)
        {
            int at = 0;
            foreach (Match m in Marks.Matches(text))
            {
                if (m.Index > at) Linked(p, text.Substring(at, m.Index - at), style, linkBrush);
                Style inner = style | For(m.Groups[1].Value[0]);
                if (inner.HasFlag(Style.Mono)) Add(p, m.Groups[2].Value, inner);
                else Styled(p, m.Groups[2].Value, inner, linkBrush);
                at = m.Index + m.Length;
            }
            if (at < text.Length) Linked(p, text.Substring(at), style, linkBrush);
        }

        private static Style For(char mark)
        {
            switch (mark)
            {
                case '*': return Style.Bold;
                case '_': return Style.Italic;
                case '~': return Style.Strike;
                default: return Style.Mono;
            }
        }

        private static void Linked(Paragraph p, string text, Style style, Brush linkBrush)
        {
            int at = 0;
            foreach (Match m in Links.Matches(text))
            {
                if (m.Index > at) Add(p, text.Substring(at, m.Index - at), style);
                string url = m.Value.TrimEnd('.', ',', ')', '!', '?', ';', ':');
                Uri uri;
                if (Uri.TryCreate(url.StartsWith("www.", StringComparison.OrdinalIgnoreCase) ? "http://" + url : url,
                                  UriKind.Absolute, out uri))
                {
                    var link = new Hyperlink { NavigateUri = uri };
                    if (linkBrush != null) link.Foreground = linkBrush;
                    link.Inlines.Add(new Run { Text = url });
                    p.Inlines.Add(link);
                    if (url.Length < m.Value.Length) Add(p, m.Value.Substring(url.Length), style);
                }
                else
                {
                    Add(p, m.Value, style);
                }
                at = m.Index + m.Length;
            }
            if (at < text.Length) Add(p, text.Substring(at), style);
        }

        private static void Add(Paragraph p, string text, Style style)
        {
            if (string.IsNullOrEmpty(text)) return;
            var run = new Run { Text = text };
            if (style.HasFlag(Style.Bold)) run.FontWeight = FontWeights.SemiBold;
            if (style.HasFlag(Style.Italic)) run.FontStyle = FontStyle.Italic;
            if (style.HasFlag(Style.Mono)) run.FontFamily = MonoFont;
            p.Inlines.Add(run);
        }

        /// <summary>Текст без знаков разметки — для превью и уведомлений.</summary>
        public static string Plain(string text)
        {
            if (string.IsNullOrEmpty(text)) return "";
            string s = Mono.Replace(text, "$1");
            return Marks.Replace(s, "$2");
        }
    }
}
