#include "page_preview.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>

PagePreview::PagePreview()
{
    setAlignment(Qt::AlignCenter);
    setFocusPolicy(Qt::ClickFocus);
}

void PagePreview::setPage(PdfDocument::Page nextPage)
{
    page = std::move(nextPage);
    textPage.reset();
    highlights.clear();
    textLoaded = false;
    imageAvailable = false;
    selecting = false;
    unsetCursor();
    clear();
}

void PagePreview::renderPage(QSize renderSize, qreal pixelRatio, const QString &failureMessage)
{
    if (!page.document)
        return;

    QTransform pageToPixels;
    auto image = page.document->renderPage(page.index, renderSize, &pageToPixels);
    imageAvailable = !image.isNull();
    if (!imageAvailable) {
        unsetCursor();
        setText(failureMessage);
    } else {
        if (!textLoaded || textPage)
            setCursor(Qt::IBeamCursor);
        const qreal pixelToLogical = 1.0 / pixelRatio;
        pageToWidget = pageToPixels * QTransform::fromScale(pixelToLogical, pixelToLogical);
        widgetToPage = pageToWidget.inverted();
        image.setDevicePixelRatio(pixelRatio);
        setPixmap(QPixmap::fromImage(image));
    }
    resize(sizeHint());
}

bool PagePreview::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride && imageAvailable && !highlights.isEmpty() &&
        static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
        event->accept();
        return true;
    }
    return QLabel::event(event);
}

void PagePreview::keyPressEvent(QKeyEvent *event)
{
    if (imageAvailable && !highlights.isEmpty() && event->matches(QKeySequence::Copy)) {
        copySelection();
        event->accept();
        return;
    }
    QLabel::keyPressEvent(event);
}

void PagePreview::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !imageAvailable) {
        QLabel::mousePressEvent(event);
        return;
    }

    setFocus(Qt::MouseFocusReason);
    if (!textLoaded) {
        textPage = page.document->textPage(page.index);
        textLoaded = true;
        if (!textPage)
            unsetCursor();
    }
    highlights.clear();
    selecting = textPage != nullptr;
    anchor = widgetToPage.map(event->position());
    extent = anchor;
    update();
    event->accept();
}

void PagePreview::mouseMoveEvent(QMouseEvent *event)
{
    if (!selecting || !event->buttons().testFlag(Qt::LeftButton)) {
        QLabel::mouseMoveEvent(event);
        return;
    }
    updateSelection(event->position());
    event->accept();
}

void PagePreview::mouseReleaseEvent(QMouseEvent *event)
{
    if (!selecting || event->button() != Qt::LeftButton) {
        QLabel::mouseReleaseEvent(event);
        return;
    }
    updateSelection(event->position());
    selecting = false;
    event->accept();
}

void PagePreview::paintEvent(QPaintEvent *event)
{
    QLabel::paintEvent(event);
    if (!imageAvailable || highlights.isEmpty())
        return;

    QPainter painter(this);
    auto color = palette().color(QPalette::Highlight);
    color.setAlpha(100);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    for (const auto &highlight : highlights)
        painter.drawPolygon(pageToWidget.map(highlight));
}

void PagePreview::contextMenuEvent(QContextMenuEvent *event)
{
    if (!imageAvailable || highlights.isEmpty())
        return;

    QMenu menu(this);
    auto *copy = menu.addAction(tr("Copy Text"));
    connect(copy, &QAction::triggered, this, &PagePreview::copySelection);
    menu.exec(event->globalPos());
}

void PagePreview::updateSelection(QPointF position)
{
    extent = widgetToPage.map(position);
    highlights = extent == anchor ? QList<QPolygonF>{}
                                  : textPage->selectionHighlights(anchor, extent);
    update();
}

void PagePreview::copySelection() const
{
    const auto text = textPage->selectedText(anchor, extent);
    if (!text.isEmpty())
        QApplication::clipboard()->setText(text);
}
