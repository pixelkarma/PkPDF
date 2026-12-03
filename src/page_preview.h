#pragma once

#include "pdf_document.h"

#include <QLabel>

class PagePreview : public QLabel
{
public:
    PagePreview();

    void setPage(PdfDocument::Page page);
    void renderPage(QSize renderSize, qreal pixelRatio, const QString &failureMessage);

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void updateSelection(QPointF position);
    void copySelection() const;

    PdfDocument::Page page;
    std::unique_ptr<PdfDocument::TextPage> textPage;
    QTransform pageToWidget;
    QTransform widgetToPage;
    QList<QPolygonF> highlights;
    QPointF anchor;
    QPointF extent;
    bool textLoaded = false;
    bool imageAvailable = false;
    bool selecting = false;
};
