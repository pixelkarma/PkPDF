#pragma once

#include "pdf_document.h"

#include <QMainWindow>
#include <QPersistentModelIndex>
#include <memory>

class QAction;
class QActionGroup;
class QCloseEvent;
class QLabel;
class QMenu;
class PageList;
class PagePreview;
class QResizeEvent;
class QScrollArea;
class QSplitter;
class QTimer;
class QWidget;
class PageModel;

class ViewerWindow : public QMainWindow
{
    Q_OBJECT

public:
    enum class Kind { Document, Bucket };

    explicit ViewerWindow(Kind kind = Kind::Document);

    bool openDocument(const QString &path);

signals:
    void pageStateChanged();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void configurePreviewControls();
    void createMenus();
    QAction *createFileMenu();
    void addRecentMenu(QMenu *fileMenu);
    void createDocumentMenu();
    void createPagesMenu(QAction *bucketExport);
    void addSelectionEditingActions(QMenu *menu);
    void addDocumentPageActions(QMenu *menu);
    void createPageContextMenu(QMenu *pagesMenu, QAction *bucketExport);
    void addPreviewToolsMenu(QMenu *pagesMenu);
    void createViewMenu();
    static void quitViewer();
    void setDocument(const QString &path, std::unique_ptr<PdfDocument> document);
    void chooseDocuments();
    void showSettings();
    void insertFromFile();
    void mergePdfs();
    void editMetadata();
    void editPassword();
    std::unique_ptr<PdfDocument> loadPdf(const QString &path, QString &error,
                                         QByteArray *enteredPassword = nullptr);
    void insertPdfFiles(const QStringList &paths, int position);
    void createEmptyWindow(Kind kind);
    void savePdf(bool selectedOnly = false);
    void updateDocumentState();
    void setThumbnailZoom();
    void showPage(const QModelIndex &index);
    QModelIndexList selectedPageIndexes() const;
    void moveSelectionToEnd(bool last);
    void duplicateSelectedPages();
    void sendPagesToNewBucket(bool move);
    void zoomActivePanel(int steps);
    void closePreview();
    void renderPreview();
    void updateStatus();

    const Kind kind;
    QSplitter *splitter;
    QWidget *documentPanel;
    PageList *pages;
    QLabel *welcome;
    QWidget *previewPanel;
    QScrollArea *previewScroll;
    PagePreview *preview;
    QActionGroup *thumbnailZoom;
    QActionGroup *pageZoom;
    QTimer *previewTimer;
    QLabel *selectionStatus;
    QLabel *fileStatus;
    QAction *closePreviewAction = nullptr;
    PageModel *model = nullptr;
    QPersistentModelIndex previewPage;
    QString documentPath;
    PdfDocument::InteractiveContent openedContent;
    PdfDocument::Metadata documentMetadata;
    QByteArray documentPassword;
    bool modified = false;
    int previousDocumentWidth = 0;
    int thumbnailWheelDelta = 0;
    int previewWheelDelta = 0;
};
