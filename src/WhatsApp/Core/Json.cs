using System;
using System.Globalization;
using System.Text;
using Windows.Data.Json;

namespace WhatsApp.Core
{
    /// <summary>
    /// Чтение и составление JSON — языка, на котором говорит ядро.
    ///
    /// Windows.Data.Json строг: GetNamedString на числе или на отсутствующем
    /// ключе бросает исключение. Ядро же опускает пустые поля, чтобы события
    /// были короче, — поэтому здесь чтение, которое отсутствие переносит
    /// спокойно и возвращает пустое.
    /// </summary>
    public static class Json
    {
        public static JsonObject Parse(string text)
        {
            JsonObject result;
            return !string.IsNullOrEmpty(text) && JsonObject.TryParse(text, out result) ? result : null;
        }

        public static JsonArray ParseArray(string text)
        {
            JsonArray result;
            return !string.IsNullOrEmpty(text) && JsonArray.TryParse(text, out result) ? result : new JsonArray();
        }

        private static IJsonValue Get(JsonObject o, string key)
        {
            if (o == null) return null;
            IJsonValue v;
            return o.TryGetValue(key, out v) ? v : null;
        }

        public static string Str(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            if (v == null) return "";
            switch (v.ValueType)
            {
                case JsonValueType.String: return v.GetString();
                case JsonValueType.Number: return v.GetNumber().ToString(CultureInfo.InvariantCulture);
                case JsonValueType.Boolean: return v.GetBoolean() ? "true" : "false";
                default: return "";
            }
        }

        public static long Num(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            if (v == null) return 0;
            if (v.ValueType == JsonValueType.Number) return (long)v.GetNumber();
            long parsed;
            if (v.ValueType == JsonValueType.String && long.TryParse(v.GetString(), out parsed)) return parsed;
            return 0;
        }

        public static double Real(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            return v != null && v.ValueType == JsonValueType.Number ? v.GetNumber() : 0;
        }

        public static bool Bool(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            return v != null && v.ValueType == JsonValueType.Boolean && v.GetBoolean();
        }

        public static JsonObject Obj(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            return v != null && v.ValueType == JsonValueType.Object ? v.GetObject() : null;
        }

        public static JsonArray Arr(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            return v != null && v.ValueType == JsonValueType.Array ? v.GetArray() : new JsonArray();
        }

        public static bool Has(this JsonObject o, string key)
        {
            IJsonValue v = Get(o, key);
            return v != null && v.ValueType != JsonValueType.Null;
        }

        /// <summary>Строка JSON с экранированием — для запросов к ядру.</summary>
        public static string Quote(string text)
        {
            var b = new StringBuilder("\"");
            foreach (char c in text ?? "")
            {
                switch (c)
                {
                    case '"': b.Append("\\\""); break;
                    case '\\': b.Append("\\\\"); break;
                    case '\n': b.Append("\\n"); break;
                    case '\r': b.Append("\\r"); break;
                    case '\t': b.Append("\\t"); break;
                    default:
                        if (c < 0x20) b.Append("\\u").Append(((int)c).ToString("x4"));
                        else b.Append(c);
                        break;
                }
            }
            return b.Append('"').ToString();
        }

        /// <summary>
        /// Составитель запросов: new Json.Builder().Add("chat", jid).Add("text", t).
        /// Короче, чем JsonObject с его CreateStringValue на каждое поле.
        /// </summary>
        public sealed class Builder
        {
            private readonly StringBuilder _b = new StringBuilder("{");

            private Builder Key(string key)
            {
                if (_b.Length > 1) _b.Append(',');
                _b.Append(Quote(key)).Append(':');
                return this;
            }

            public Builder Add(string key, string value)
            {
                Key(key)._b.Append(Quote(value));
                return this;
            }

            public Builder Add(string key, long value)
            {
                Key(key)._b.Append(value.ToString(CultureInfo.InvariantCulture));
                return this;
            }

            public Builder Add(string key, bool value)
            {
                Key(key)._b.Append(value ? "true" : "false");
                return this;
            }

            public Builder Add(string key, string[] values)
            {
                Key(key)._b.Append('[');
                for (int i = 0; i < values.Length; i++)
                {
                    if (i > 0) _b.Append(',');
                    _b.Append(Quote(values[i]));
                }
                _b.Append(']');
                return this;
            }

            public override string ToString()
            {
                return _b.ToString() + "}";
            }
        }
    }
}
