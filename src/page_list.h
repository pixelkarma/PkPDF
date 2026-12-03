#pragma once

#include <QListView>

class PageList : public QListView
{
public:
    enum class Layout { Grid, Single, Facing };

    explicit PageList(QWidget *parent, bool allowReordering);

    Layout currentPageLayout() const { return pageLayout; }
    void setPageLayout(Layout layout);
    void setThumbnailSize(QSize size);
    void setEmptyText(const QString &text);
    bool canPaste() const;
    void copySelection(bool cut);
    void pastePages();

protected:
    QItemSelectionModel::SelectionFlags selectionCommand(
        const QModelIndex &index, const QEvent *event) const override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void startDrag(Qt::DropActions supportedActions) override;

private:
    void updateGridSize();
    bool isPageDrag(const QDropEvent *event) const;
    bool canPlace(const QModelIndex &target) const;

    const bool allowReordering;
    QSize thumbnailSize;
    Layout pageLayout = Layout::Grid;
    QString emptyText;
    QModelIndexList draggedIndexes;
};
