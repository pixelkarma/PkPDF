#include "page_list.h"
#include "page_model.h"

#include <QApplication>
#include <QClipboard>
#include <QDrag>
#include <QDropEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QScrollBar>
#include <QTimer>

namespace {
constexpr auto pageDragFormat = "application/x-pkpdf-page-drag";
constexpr auto clipboardFormat = "application/x-pkpdf-pages";
QPointer<PageList> dragSource;

class PageClipboard : public QMimeData
{
public:
    explicit PageClipboard(QList<PdfDocument::Page> pages) : pages(std::move(pages))
    {
        setData(QLatin1String(clipboardFormat), "1");
    }

    QList<PdfDocument::Page> pages;
};

class PageDelegate : public QStyledItemDelegate
{
public:
    explicit PageDelegate(PageList *view) : QStyledItemDelegate(view), view(view) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const auto *model = static_cast<const PageModel *>(index.model());
        const int number = model->pageNumber(index);
        if (number == 0)
            return;
        if (!facing) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        const bool rightPage = number % 2 == 1;
        const int binding = view->gridSize().width();
        const int cellLeft = rightPage ? binding : 0;
        const int columnOffset = view->horizontalScrollBar()->value();
        const QRect cell(cellLeft - columnOffset, option.rect.top(), binding,
                         view->gridSize().height());
        const auto icon = index.data(Qt::DecorationRole).value<QIcon>();
        const auto size = icon.actualSize(view->iconSize());
        const int x = rightPage ? cell.left() : cell.right() - size.width() + 1;
        const QRect image(x, cell.top(), size.width(), size.height());
        const QRect label(x, cell.top() + view->iconSize().height(), size.width(),
                          cell.height() - view->iconSize().height());

        painter->save();
        if (option.state.testFlag(QStyle::State_Selected)) {
            painter->fillRect(label, option.palette.highlight());
            painter->setPen(option.palette.highlightedText().color());
        } else {
            painter->setPen(option.palette.text().color());
        }
        icon.paint(painter, image);
        painter->drawText(label, Qt::AlignCenter, index.data(Qt::DisplayRole).toString());
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return facing ? view->gridSize() : QStyledItemDelegate::sizeHint(option, index);
    }

    bool facing = false;

private:
    PageList *view;
};
}

PageList::PageList(QWidget *parent, bool allowReordering)
    : QListView(parent), allowReordering(allowReordering)
{
    setItemDelegate(new PageDelegate(this));
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setSpacing(0);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setDragDropMode(QAbstractItemView::DragDrop);
    // Static icon layout disables drops on the viewport independently of the view.
    viewport()->setAcceptDrops(true);
    setDragDropOverwriteMode(false);
    setDropIndicatorShown(allowReordering);
    setDefaultDropAction(Qt::MoveAction);
}

void PageList::setPageLayout(Layout layout)
{
    pageLayout = layout;
    static_cast<PageDelegate *>(itemDelegate())->facing = layout == Layout::Facing;
    viewport()->update();
    updateGridSize();
}

void PageList::setThumbnailSize(QSize size)
{
    thumbnailSize = size;
    updateGridSize();
}

void PageList::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    updateGridSize();
}

QItemSelectionModel::SelectionFlags PageList::selectionCommand(
    const QModelIndex &index, const QEvent *event) const
{
    if (event && (event->type() == QEvent::MouseButtonPress ||
                  event->type() == QEvent::MouseButtonRelease) &&
        static_cast<const QMouseEvent *>(event)->button() == Qt::RightButton)
        return QItemSelectionModel::NoUpdate;

    return QListView::selectionCommand(index, event);
}

void PageList::updateGridSize()
{
    if (thumbnailSize.isEmpty())
        return;

    const int columns = pageLayout == Layout::Facing ? 2 : 1;
    const int columnWidth = qMax(1, (viewport()->width() - 2) / columns);
    QSize icon = thumbnailSize;
    if (pageLayout == Layout::Facing && icon.width() > columnWidth - 28)
        icon = icon.scaled(qMax(1, columnWidth - 28), icon.height(), Qt::KeepAspectRatio);

    QSize cell = icon + QSize(28, 34);
    if (pageLayout != Layout::Grid)
        cell.setWidth(columnWidth);

    if (icon != iconSize())
        setIconSize(icon);
    if (cell != gridSize())
        setGridSize(cell);
}

void PageList::setEmptyText(const QString &text)
{
    emptyText = text;
    viewport()->update();
}

void PageList::paintEvent(QPaintEvent *event)
{
    QListView::paintEvent(event);
    if (model() && static_cast<PageModel *>(model())->pageCount() == 0 && !emptyText.isEmpty()) {
        QPainter painter(viewport());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(viewport()->rect().adjusted(16, 16, -16, -16),
                         Qt::AlignCenter | Qt::TextWordWrap, emptyText);
    }
}

bool PageList::canPaste() const
{
    return model() && dynamic_cast<const PageClipboard *>(QApplication::clipboard()->mimeData());
}

void PageList::copySelection(bool cut)
{
    if (!model())
        return;
    auto *pageModel = static_cast<PageModel *>(model());
    const auto selection = selectedIndexes();
    auto contents = pageModel->pageRefs(selection);
    if (contents.isEmpty())
        return;

    QApplication::clipboard()->setMimeData(new PageClipboard(std::move(contents)));
    if (cut)
        pageModel->removePages(selection);
}

void PageList::pastePages()
{
    if (!canPaste())
        return;

    const auto *clipboard = static_cast<const PageClipboard *>(QApplication::clipboard()->mimeData());
    auto *pageModel = static_cast<PageModel *>(model());
    const int current = pageModel->pageNumber(currentIndex());
    pageModel->insertPages(allowReordering && current > 0 ? current : pageModel->pageCount(),
                           clipboard->pages);
}

bool PageList::canPlace(const QModelIndex &target) const
{
    return model() && (dragSource != this || !selectionModel()->isSelected(target));
}

bool PageList::isPageDrag(const QDropEvent *event) const
{
    return dragSource && (allowReordering || dragSource != this)
        && event->mimeData()->hasFormat(QLatin1String(pageDragFormat));
}

void PageList::startDrag(Qt::DropActions)
{
    draggedIndexes = selectedIndexes();
    if (draggedIndexes.isEmpty())
        return;

    dragSource = this;
    auto *drag = new QDrag(this);
    auto *mime = model()->mimeData(draggedIndexes);
    mime->setData(QLatin1String(pageDragFormat), "1");
    drag->setMimeData(mime);
    const auto icon = draggedIndexes.first().data(Qt::DecorationRole).value<QIcon>();
    drag->setPixmap(icon.pixmap(iconSize().boundedTo({80, 100})));
    drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);
    dragSource.clear();
    draggedIndexes.clear();
}

static void acceptPageDrag(QDropEvent *event, bool withinDocument)
{
    const bool controlHeld = event->modifiers().testFlag(Qt::ControlModifier);
    const bool move = withinDocument ? !controlHeld : controlHeld;
    event->setDropAction(move ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
}

void PageList::dragEnterEvent(QDragEnterEvent *event)
{
    if (isPageDrag(event) && model())
        acceptPageDrag(event, dragSource == this);
    else
        event->ignore();
}

void PageList::dragMoveEvent(QDragMoveEvent *event)
{
    if (!isPageDrag(event)) {
        event->ignore();
        return;
    }

    QAbstractItemView::dragMoveEvent(event);
    if (canPlace(indexAt(event->position().toPoint())))
        acceptPageDrag(event, dragSource == this);
    else
        event->ignore();
}

void PageList::dropEvent(QDropEvent *event)
{
    const QPersistentModelIndex target(indexAt(event->position().toPoint()));
    if (!isPageDrag(event) || !canPlace(target)) {
        event->ignore();
        return;
    }

    auto *destination = static_cast<PageModel *>(model());
    auto *origin = static_cast<PageModel *>(dragSource->model());
    const auto selection = dragSource->draggedIndexes;
    acceptPageDrag(event, origin == destination);
    const bool cut = event->dropAction() == Qt::MoveAction;
    const int number = destination->pageNumber(target);

    if (origin != destination) {
        destination->insertPages(allowReordering && number > 0 ? number - 1 : destination->pageCount(),
                                 origin->pageRefs(selection));
        if (cut)
            origin->removePages(selection);
        return;
    }

    if (number == 0) {
        if (cut) {
            for (int row = origin->rowCount() - 1; row >= 0; --row) {
                const auto last = origin->index(row);
                if (origin->pageNumber(last) > 0 && !selection.contains(last)) {
                    origin->reorder(selection, last, PageModel::Placement::After);
                    break;
                }
            }
        } else {
            destination->insertPages(destination->pageCount(), origin->pageRefs(selection));
        }
        return;
    }

    const auto position = viewport()->mapToGlobal(event->position().toPoint());
    QTimer::singleShot(0, this, [this, target, position, cut] {
        using Placement = PageModel::Placement;
        auto *pageModel = static_cast<PageModel *>(model());
        QMenu menu(this);
        const auto addPlacement = [&](const QString &label, Placement placement) {
            auto *action = menu.addAction(label);
            connect(action, &QAction::triggered, this, [this, pageModel, target, placement, cut] {
                if (cut || placement == Placement::Swap) {
                    pageModel->reorder(selectedIndexes(), target, placement);
                } else if (const int page = pageModel->pageNumber(target); page > 0) {
                    pageModel->insertPages(placement == Placement::Before ? page - 1 : page,
                                           pageModel->pageRefs(selectedIndexes()));
                }
            });
        };
        addPlacement(cut ? tr("Place Before") : tr("Copy Before"), Placement::Before);
        addPlacement(cut ? tr("Place After") : tr("Copy After"), Placement::After);
        addPlacement(tr("Swap"), Placement::Swap);
        menu.addSeparator();
        menu.addAction(tr("Cancel"));
        menu.exec(position);
    });
}
