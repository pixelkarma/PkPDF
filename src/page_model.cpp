#include "page_model.h"
#include "pdf_document.h"

#include <QPixmap>
#include <QSet>
#include <algorithm>

PageModel::PageModel(std::unique_ptr<PdfDocument> document, QObject *parent)
    : QAbstractListModel(parent)
{
    if (!document)
        return;

    const auto source = std::shared_ptr<PdfDocument>(std::move(document));
    for (int page = 0; page < source->pageCount(); ++page) {
        order.append(nextId);
        entries.insert(nextId++, {source, page});
    }
}

PageModel::~PageModel() = default;

int PageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : pageCount() + leadingSpace;
}

QVariant PageModel::data(const QModelIndex &index, int role) const
{
    const int source = sourcePage(index);
    if (source < 0)
        return {};

    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
        return tr("Page %1").arg(pageNumber(index));
    case Qt::DecorationRole: {
        if (auto *cached = thumbnails.object(source))
            return *cached;
        const QIcon icon(QPixmap::fromImage(renderPage(index, thumbnailSize)));
        thumbnails.insert(source, new QIcon(icon));
        return icon;
    }
    default:
        return {};
    }
}

Qt::ItemFlags PageModel::flags(const QModelIndex &index) const
{
    if (sourcePage(index) < 0)
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled;
}

Qt::DropActions PageModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

int PageModel::sourcePage(const QModelIndex &index) const
{
    const int number = pageNumber(index);
    return number > 0 ? order.at(number - 1) : -1;
}

int PageModel::pageNumber(const QModelIndex &index) const
{
    if (index.model() != this || index.row() < leadingSpace || index.row() >= rowCount())
        return 0;
    return index.row() - leadingSpace + 1;
}

int PageModel::pageCount() const
{
    return order.size();
}

void PageModel::setFacingPages(bool facing)
{
    const int space = facing ? 1 : 0;
    if (space == leadingSpace)
        return;

    if (space) {
        beginInsertRows({}, 0, 0);
        leadingSpace = space;
        endInsertRows();
    } else {
        beginRemoveRows({}, 0, 0);
        leadingSpace = space;
        endRemoveRows();
    }
}

void PageModel::reorder(const QModelIndexList &selection, const QModelIndex &target,
                        Placement placement)
{
    const int destination = sourcePage(target);
    if (destination < 0)
        return;

    QSet<int> selected;
    for (const auto &index : selection) {
        const int source = sourcePage(index);
        if (source >= 0)
            selected.insert(source);
    }
    if (selected.isEmpty() || selected.contains(destination))
        return;

    QList<int> moving;
    for (int source : order) {
        if (selected.contains(source))
            moving.append(source);
    }

    QList<int> updated;
    updated.reserve(order.size());
    for (int source : order) {
        if (source == destination) {
            if (placement == Placement::After)
                updated.append(source);
            updated.append(moving);
            if (placement == Placement::Before)
                updated.append(source);
        } else if (!selected.contains(source)) {
            updated.append(source);
        } else if (placement == Placement::Swap && source == moving.first()) {
            updated.append(destination);
        }
    }

    if (updated == order)
        return;

    emit layoutAboutToBeChanged();
    const auto previousIndexes = persistentIndexList();
    QHash<int, int> positions;
    positions.reserve(updated.size());
    for (qsizetype row = 0; row < updated.size(); ++row)
        positions[updated.at(row)] = row + leadingSpace;

    QModelIndexList newIndexes;
    newIndexes.reserve(previousIndexes.size());
    for (const auto &previous : previousIndexes) {
        const int source = sourcePage(previous);
        newIndexes.append(source < 0 ? previous : index(positions.value(source)));
    }

    order = std::move(updated);
    changePersistentIndexList(previousIndexes, newIndexes);
    emit layoutChanged();
}

QList<PdfDocument::Page> PageModel::pageRefs(const QModelIndexList &selection) const
{
    QList<int> rows;
    for (const auto &index : selection) {
        const int page = pageNumber(index);
        if (page)
            rows.append(page - 1);
    }
    std::sort(rows.begin(), rows.end());

    QList<PdfDocument::Page> result;
    for (int row : rows)
        result.append(entries.value(order.at(row)));
    return result;
}

QList<PdfDocument::Page> PageModel::allPages() const
{
    QList<PdfDocument::Page> result;
    result.reserve(order.size());
    for (int id : order)
        result.append(entries.value(id));
    return result;
}

void PageModel::insertPages(int position, const QList<PdfDocument::Page> &pages)
{
    if (pages.isEmpty())
        return;
    position = qBound(0, position, pageCount());
    beginInsertRows({}, position + leadingSpace, position + leadingSpace + pages.size() - 1);
    for (const auto &page : pages) {
        order.insert(position++, nextId);
        entries.insert(nextId++, page);
    }
    endInsertRows();
}

void PageModel::removePages(const QModelIndexList &selection)
{
    QList<int> rows;
    for (const auto &index : selection) {
        const int page = pageNumber(index);
        if (page)
            rows.append(page - 1);
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>{});
    for (int row : rows) {
        beginRemoveRows({}, row + leadingSpace, row + leadingSpace);
        const int id = order.takeAt(row);
        thumbnails.remove(id);
        entries.remove(id);
        endRemoveRows();
    }
}

void PageModel::setThumbnailSize(QSize size)
{
    if (size == thumbnailSize)
        return;

    thumbnailSize = size;
    thumbnails.clear();
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {Qt::DecorationRole});
}

PdfDocument::InteractiveContent PageModel::interactiveContent(const QModelIndex &index) const
{
    const auto page = entries.constFind(sourcePage(index));
    return page == entries.cend() ? PdfDocument::InteractiveContent{}
                                 : page->document->pageInteractiveContent(page->index);
}

PdfDocument::Page PageModel::pageReference(const QModelIndex &index) const
{
    return entries.value(sourcePage(index));
}

QImage PageModel::renderPage(const QModelIndex &index, QSize size) const
{
    const auto page = pageReference(index);
    return page.document ? page.document->renderPage(page.index, size) : QImage{};
}
