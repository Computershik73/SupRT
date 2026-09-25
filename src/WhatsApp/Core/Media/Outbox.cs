using System;
using System.Threading.Tasks;
using Windows.Storage;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Папка исходящих вложений (LocalFolder\wa\outbox). Выбранный системой
    /// файл приложение может читать, но не по пути, а ядро читает именно по
    /// пути. Поэтому перед отправкой вложение копируется сюда; копия и
    /// становится «скачанным» файлом отправленного сообщения.
    /// </summary>
    public static class Outbox
    {
        public static async Task<StorageFolder> FolderAsync()
        {
            StorageFolder wa = await ApplicationData.Current.LocalFolder.CreateFolderAsync(
                "wa", CreationCollisionOption.OpenIfExists);
            return await wa.CreateFolderAsync("outbox", CreationCollisionOption.OpenIfExists);
        }

        public static async Task<string> CopyAsync(StorageFile file)
        {
            if (file == null) return null;
            StorageFolder folder = await FolderAsync();
            string name = Guid.NewGuid().ToString("N").Substring(0, 12) + file.FileType.ToLowerInvariant();
            StorageFile copy = await file.CopyAsync(folder, name, NameCollisionOption.ReplaceExisting);
            return copy.Path;
        }

        /// <summary>Новый пустой файл для своих заготовок (превью видео).</summary>
        public static async Task<StorageFile> CreateAsync(string extension)
        {
            StorageFolder folder = await FolderAsync();
            return await folder.CreateFileAsync(Guid.NewGuid().ToString("N").Substring(0, 12) + extension,
                                                CreationCollisionOption.ReplaceExisting);
        }
    }
}
