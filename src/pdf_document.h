#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QMap>
#include <QPolygonF>
#include <QTransform>
#include <memory>

class PdfDocument
{
public:
    struct Page {
        std::shared_ptr<PdfDocument> document;
        int index = -1;
    };

    struct InteractiveContent {
        bool annotations = false;
        bool formFields = false;
        bool scanIncomplete = false;
    };

    class TextPage
    {
    public:
        ~TextPage();
        QList<QPolygonF> selectionHighlights(QPointF start, QPointF end) const;
        QString selectedText(QPointF start, QPointF end) const;

    private:
        friend class PdfDocument;
        TextPage();
        struct State;
        std::unique_ptr<State> state;
    };

    using Metadata = QMap<QString, QString>;

    static constexpr int maximumPasswordBytes = 127;
    static bool savePages(const QList<Page> &pages, const QString &path, const Metadata &metadata,
                          const QByteArray &password, QString &error);
    static std::unique_ptr<PdfDocument> open(const QString &path, QString &error);
    ~PdfDocument();

    bool needsPassword() const;
    bool unlock(const QByteArray &password, QString &error);
    Metadata metadata() const;
    int pageCount() const;
    InteractiveContent interactiveContent() const;
    InteractiveContent pageInteractiveContent(int index) const;
    std::unique_ptr<TextPage> textPage(int index) const;
    QImage renderPage(int index, QSize maximumSize, QTransform *pageToPixels = nullptr) const;

private:
    PdfDocument();
    struct State;
    std::unique_ptr<State> state;
};
