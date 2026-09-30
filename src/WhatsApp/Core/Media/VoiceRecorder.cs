using System;
using System.Threading.Tasks;
using Windows.Media.Capture;
using Windows.Media.MediaProperties;
using Windows.Storage;

namespace WhatsApp.Core.Media
{
    /// <summary>
    /// Запись голосового с микрофона. Пишется WAV (16 кГц, моно): его ядро
    /// перекладывает в Ogg/Opus — голосовые WhatsApp только такие, а
    /// кодировать Opus система не умеет (wa_voice_encode).
    ///
    /// Если WAV записать не дают, пишется M4A (AAC) — такое голосовое
    /// телефоны тоже играют, хоть оно и не «родное».
    /// </summary>
    public sealed class VoiceRecorder
    {
        private MediaCapture _capture;
        private StorageFile _file;
        private DateTime _started;

        /// <summary>Записано WAV (иначе M4A).</summary>
        public bool IsWav { get; private set; }

        public bool IsRecording { get { return _capture != null; } }

        public TimeSpan Elapsed { get { return _capture != null ? DateTime.UtcNow - _started : TimeSpan.Zero; } }

        public async Task StartAsync()
        {
            var capture = new MediaCapture();
            try
            {
                await capture.InitializeAsync(new MediaCaptureInitializationSettings
                {
                    StreamingCaptureMode = StreamingCaptureMode.Audio
                });

                try
                {
                    MediaEncodingProfile wav = MediaEncodingProfile.CreateWav(AudioEncodingQuality.Low);
                    wav.Audio = AudioEncodingProperties.CreatePcm(16000, 1, 16);
                    _file = await Outbox.CreateAsync(".wav");
                    await capture.StartRecordToStorageFileAsync(wav, _file);
                    IsWav = true;
                }
                catch (Exception error)
                {
                    Log.Write("chat", "запись WAV не пошла, пишем M4A: " + error.Message);
                    await DeleteAsync(_file);
                    _file = await Outbox.CreateAsync(".m4a");
                    await capture.StartRecordToStorageFileAsync(MediaEncodingProfile.CreateM4a(AudioEncodingQuality.Medium), _file);
                    IsWav = false;
                }
            }
            catch (Exception)
            {
                capture.Dispose();
                await DeleteAsync(_file);
                _file = null;
                throw;
            }
            _capture = capture;
            _started = DateTime.UtcNow;
        }

        /// <summary>Остановить; путь к записи и её длина.</summary>
        public async Task<StorageFile> StopAsync()
        {
            MediaCapture capture = _capture;
            _capture = null;
            if (capture == null) return null;
            try
            {
                await capture.StopRecordAsync();
            }
            finally
            {
                capture.Dispose();
            }
            return _file;
        }

        /// <summary>Остановить и выбросить.</summary>
        public async Task CancelAsync()
        {
            try
            {
                await StopAsync();
            }
            catch (Exception error)
            {
                Log.Write("chat", "запись не остановилась: " + error.Message);
            }
            await DeleteAsync(_file);
            _file = null;
        }

        private static async Task DeleteAsync(StorageFile file)
        {
            if (file == null) return;
            try
            {
                await file.DeleteAsync();
            }
            catch (Exception)
            {
                // Не страшно: папка исходящих чистится вместе с кэшем.
            }
        }
    }
}
