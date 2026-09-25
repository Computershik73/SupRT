using System;
using System.Collections.Generic;
using Windows.UI.Xaml;
using WhatsApp.Core.Media;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Один таймер на все движущиеся стикеры экрана. Каждая анимация сама
    /// знает, пришло ли время её следующего кадра (AnimatedWebP — по
    /// длительностям из файла, Lottie — по частоте сцены); таймер лишь будит
    /// их. Когда двигаться нечему, он стоит.
    /// </summary>
    public static class StickerPlayer
    {
        private static readonly List<IStickerAnimation> _playing = new List<IStickerAnimation>();
        private static DispatcherTimer _timer;

        public static void Play(IStickerAnimation animation)
        {
            if (animation == null || _playing.Contains(animation)) return;
            animation.Shown = true;
            _playing.Add(animation);
            if (_timer == null)
            {
                _timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(33) };
                _timer.Tick += OnTick;
            }
            if (!_timer.IsEnabled) _timer.Start();
        }

        public static void Stop(IStickerAnimation animation)
        {
            if (animation == null) return;
            animation.Shown = false;
            _playing.Remove(animation);
            animation.Dispose();
            if (_playing.Count == 0 && _timer != null) _timer.Stop();
        }

        /// <summary>Уход со страницы: всё останавливается и освобождается.</summary>
        public static void StopAll()
        {
            foreach (IStickerAnimation a in _playing.ToArray()) Stop(a);
        }

        private static void OnTick(object sender, object e)
        {
            foreach (IStickerAnimation a in _playing.ToArray())
            {
                if (!a.Shown) continue;
                if (!a.Advance()) Stop(a);  // сорвалось — остаётся последний кадр
            }
        }
    }
}
