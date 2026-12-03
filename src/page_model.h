#pragma once

#include "pdf_document.h"

#include <QAbstractListModel>
#include <QCache>
#include <QIcon>
#include <QHash>
#include <memory>

class PageModel : public QAbstractListModel
{
public:
    static constexpr QSize baseThumbnailSize{112, 144};

    enum class Placement { Before, After, Swap };

    explicit PageModel(std::unique_ptr<PdfDocument> document, QObject *parent);
    ~PageModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    Qt::DropActions supportedDropActions() const override;
    int pageNumber(const QModelIndex &index) const;
    int pageCount() const;
    void setFacingPages(bool facing);
    void reorder(const QModelIndexList &selection, const QModelIndex &target, Placement placement);
    QList<PdfDocument::Page> pageRefs(const QModelIndexList &selection) const;
    QList<PdfDocument::Page> allPages() const;
    void insertPages(int position, const QList<PdfDocument::Page> &pages);
    void removePages(const QModelIndexList &selection);
    void setThumbnailSize(QSize size);
    PdfDocument::InteractiveContent interactiveContent(const QModelIndex &index) const;
    PdfDocument::Page pageReference(const QModelIndex &index) const;
    QImage renderPage(const QModelIndex &index, QSize size) const;

private:
    int sourcePage(const QModelIndex &index) const;

    QList<int> order;
    QHash<int, PdfDocument::Page> entries;
    int nextId = 0;
    int leadingSpace = 0;
    QSize thumbnailSize = baseThumbnailSize;
    mutable QCache<int, QIcon> thumbnails{128};
};
