using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Windows.UI.Xaml.Media;
using WhatsApp.Core;
using WhatsApp.Core.Media;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Аватарки. Ядро кэширует их файлами (на сутки, отсутствие — на шесть
    /// часов), здесь — только разбор в размер кружка и ограничение: не больше
    /// двух запросов разом, иначе список из сотни чатов открывает сотню
    /// соединений.
    /// </summary>
    public static class Avatars
    {
        private static readonly SemaphoreSlim _network = new SemaphoreSlim(2);
        private static readonly Dictionary<string, string> _paths = new Dictionary<string, string>();

        public static async Task<ImageSource> GetAsync(string jid, int side)
        {
            if (string.IsNullOrEmpty(jid) || !WaClient.Current.IsCreated) return null;
            string path;
            if (!_paths.TryGetValue(jid, out path))
            {
                await _network.WaitAsync();
                try
                {
                    path = await WaClient.Current.ProfilePictureAsync(jid, false);
                }
                catch (Exception)
                {
                    // Не в сети, скрыта, запрос не прошёл — останутся буквы.
                    return null;
                }
                finally
                {
                    _network.Release();
                }
                if (!string.IsNullOrEmpty(path)) _paths[jid] = path;
            }
            return string.IsNullOrEmpty(path) ? null : await ImageLoader.FromFileAsync(path, side);
        }

        /// <summary>Аватарка сменилась: забыть и файл, и разобранное.</summary>
        public static void Forget(string jid)
        {
            string path;
            if (_paths.TryGetValue(jid, out path))
            {
                ImageLoader.Forget(path);
                _paths.Remove(jid);
            }
        }
    }
}
