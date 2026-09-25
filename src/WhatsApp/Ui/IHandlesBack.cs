namespace WhatsApp.Ui
{
    /// <summary>
    /// Страница, у которой поверх содержимого бывает открыто своё (выбор
    /// реакции, ответ, правка) — «назад» сначала закрывает его (как в Lovit).
    /// </summary>
    public interface IHandlesBack
    {
        /// <summary>true — разобрались сами, страницу не закрывать.</summary>
        bool HandleBack();
    }
}
