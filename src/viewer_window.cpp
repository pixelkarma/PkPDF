#include "viewer_window.h"
#include "page_model.h"
#include "page_list.h"
#include "page_preview.h"
#include "viewer_dialogs.h"
#include "viewer_settings.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <initializer_list>

namespace {

bool quitting = false;
bool discardAllOnQuit = false;

void addZoomLevels(QActionGroup *group, std::initializer_list<int> levels, bool relativeToFit = false)
{
    for (int level : levels) {
        const auto label = relativeToFit && level == 100 ? QObject::tr("Fit Page")
                                                        : QObject::tr("%1%").arg(level);
        auto *action = new QAction(label, group);
        action->setCheckable(true);
        action->setData(level);
        action->setChecked(level == 100);
    }
}

void stepZoom(QActionGroup *group, int steps)
{
    if (!group->isEnabled() || steps == 0)
        return;

    const auto levels = group->actions();
    const auto current = levels.indexOf(group->checkedAction());
    const auto next = qBound(qsizetype{0}, current + steps, levels.size() - 1);
    if (next != current)
        levels.at(next)->trigger();
}

QString interactiveContentNotice(const PdfDocument::InteractiveContent &content)
{
    QString notice;
    if (content.annotations && content.formFields)
        notice = QObject::tr("This PDF contains annotations and interactive form fields.");
    else if (content.annotations)
        notice = QObject::tr("This PDF contains annotations.");
    else if (content.formFields)
        notice = QObject::tr("This PDF contains interactive form fields.");

    if (content.scanIncomplete) {
        if (!notice.isEmpty())
            notice += QStringLiteral("\n\n");
        notice += QObject::tr("The check for annotations and form fields could not be completed.");
    }
    return notice;
}

} // namespace

ViewerWindow::ViewerWindow(Kind kind)
    : kind(kind),
      splitter(new QSplitter(Qt::Horizontal, this)),
      documentPanel(new QWidget(splitter)),
      pages(new PageList(documentPanel, kind == Kind::Document)),
      welcome(new QLabel(tr("Open a PDF to view its pages."), documentPanel)),
      previewPanel(new QWidget(splitter)),
      previewScroll(new QScrollArea(previewPanel)),
      preview(new PagePreview),
      thumbnailZoom(new QActionGroup(this)),
      pageZoom(new QActionGroup(this)),
      previewTimer(new QTimer(this)),
      selectionStatus(new QLabel(this)),
      fileStatus(new QLabel(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("PkPDF"));
    resize(1000, 700);

    auto *documentLayout = new QVBoxLayout(documentPanel);
    documentLayout->setContentsMargins(0, 0, 0, 0);
    documentLayout->setSpacing(0);
    documentLayout->addWidget(pages, 1);
    documentLayout->addWidget(welcome, 1);
    welcome->setAlignment(Qt::AlignCenter);

    pages->setAccessibleName(tr("Document pages"));
    pages->hide();

    auto *previewLayout = new QVBoxLayout(previewPanel);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->setSpacing(0);
    previewLayout->addWidget(previewScroll, 1);
    previewScroll->setAlignment(Qt::AlignCenter);
    previewScroll->setWidget(preview);
    previewPanel->hide();
    pages->viewport()->installEventFilter(this);
    previewScroll->viewport()->installEventFilter(this);
    preview->installEventFilter(this);

    splitter->setChildrenCollapsible(false);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    statusBar()->addWidget(selectionStatus, 1);
    statusBar()->addPermanentWidget(fileStatus);
    updateStatus();

    configurePreviewControls();
    createMenus();
    setThumbnailZoom();

    previewTimer->setSingleShot(true);
    previewTimer->setInterval(80);
    connect(previewTimer, &QTimer::timeout, this, &ViewerWindow::renderPreview);
    connect(splitter, &QSplitter::splitterMoved, this, [this] {
        if (previewPage.isValid())
            previewTimer->start();
    });
    connect(pages, &QListView::doubleClicked, this, [this](const QModelIndex &index) {
        if (index.isValid())
            showPage(index);
    });

    if (kind == Kind::Bucket) {
        setDocument({}, {});
        static int bucketNumber = 0;
        setWindowTitle(tr("Bucket %1 — PkPDF").arg(++bucketNumber));
        resize(720, 520);
    }
}

void ViewerWindow::configurePreviewControls()
{
    closePreviewAction = new QAction(tr("Close Preview"), this);
    closePreviewAction->setShortcut(QKeySequence(Qt::Key_Escape));
    closePreviewAction->setEnabled(false);
    addAction(closePreviewAction);
    connect(closePreviewAction, &QAction::triggered, this, &ViewerWindow::closePreview);

    addZoomLevels(thumbnailZoom, {50, 75, 100, 125, 150, 200});
    thumbnailZoom->setEnabled(false);
    connect(thumbnailZoom, &QActionGroup::triggered, this, &ViewerWindow::setThumbnailZoom);

    addZoomLevels(pageZoom, {50, 75, 100, 125, 150, 200, 300, 400}, true);
    connect(pageZoom, &QActionGroup::triggered, this, &ViewerWindow::renderPreview);

    auto *openPage = new QAction(pages);
    openPage->setShortcuts({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    openPage->setShortcutContext(Qt::WidgetShortcut);
    pages->addAction(openPage);
    connect(openPage, &QAction::triggered, this, [this] {
        const auto index = pages->currentIndex();
        if (index.isValid())
            showPage(index);
    });
}

void ViewerWindow::zoomActivePanel(int steps)
{
    stepZoom(previewPage.isValid() ? pageZoom : thumbnailZoom, steps);
}

void ViewerWindow::chooseDocuments()
{
    const auto paths = QFileDialog::getOpenFileNames(
        this, tr("Open PDF"), {}, tr("PDF documents (*.pdf)"));
    for (const auto &path : paths)
        openDocument(path);
}

void ViewerWindow::showSettings()
{
    if (const auto preferences = ViewerDialogs::editSettings(this, ViewerSettings::loadPreferences()))
        ViewerSettings::savePreferences(*preferences);
}

void ViewerWindow::insertFromFile()
{
    if (!model)
        return;

    int position = model->pageCount();
    for (const auto &index : selectedPageIndexes()) {
        const int page = model->pageNumber(index);
        if (page > 0)
            position = std::min(position, page - 1);
    }

    const auto path = QFileDialog::getOpenFileName(
        this, tr("Insert Pages from PDF"), {}, tr("PDF documents (*.pdf)"));
    if (path.isEmpty())
        return;
    insertPdfFiles({path}, position);
}

void ViewerWindow::editMetadata()
{
    auto edited = ViewerDialogs::editMetadata(this, documentMetadata);
    if (edited && (edited->stripRequested || edited->fields != documentMetadata)) {
        documentMetadata = std::move(edited->fields);
        modified = true;
    }
}

void ViewerWindow::editPassword()
{
    auto password = ViewerDialogs::editPassword(this, !documentPassword.isEmpty());
    if (password && *password != documentPassword) {
        documentPassword = std::move(*password);
        modified = true;
    }
}

std::unique_ptr<PdfDocument> ViewerWindow::loadPdf(const QString &path, QString &error,
                                                    QByteArray *enteredPassword)
{
    auto document = PdfDocument::open(path, error);
    if (!document || !document->needsPassword())
        return document;

    const auto filename = QFileInfo(path).fileName();
    bool retry = false;
    while (true) {
        const auto password = ViewerDialogs::requestPassword(isVisible() ? this : nullptr, filename, retry);
        if (!password)
            return {};
        if (!password->contains(char{0}) && document->unlock(*password, error)) {
            if (enteredPassword)
                *enteredPassword = *password;
            return document;
        }
        if (!error.isEmpty())
            return {};
        retry = true;
    }
}

void ViewerWindow::mergePdfs()
{
    if (!model)
        return;

    const auto paths = QFileDialog::getOpenFileNames(
        this, tr("Choose PDFs to Merge"), {}, tr("PDF documents (*.pdf)"));
    if (paths.isEmpty())
        return;

    if (const auto orderedPaths = ViewerDialogs::orderMergeFiles(this, paths))
        insertPdfFiles(*orderedPaths, model->pageCount());
}

void ViewerWindow::insertPdfFiles(const QStringList &paths, int position)
{
    QList<PdfDocument::Page> contents;
    for (const auto &path : paths) {
        QString error;
        std::shared_ptr<PdfDocument> source = loadPdf(path, error);
        if (!source && error.isEmpty())
            return;
        if (!source || source->pageCount() == 0) {
            if (source)
                error = tr("This PDF contains no pages.");
            QMessageBox::warning(this, tr("Could Not Insert PDF"),
                                 tr("%1\n\n%2").arg(QFileInfo(path).fileName(), error));
            return;
        }
        for (int page = 0; page < source->pageCount(); ++page)
            contents.append({source, page});
    }
    model->insertPages(position, contents);
}

bool ViewerWindow::openDocument(const QString &path)
{
    QString error;
    QByteArray password;
    auto document = loadPdf(path, error, &password);
    if (!document && error.isEmpty())
        return false;
    if (!document) {
        QMessageBox::warning(isVisible() ? this : nullptr,
                             tr("Could Not Open PDF"),
                             tr("%1\n\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }

    const auto content = document->interactiveContent();
    ViewerSettings::rememberDocument(path);
    auto *window = model ? new ViewerWindow : this;
    window->documentPassword = std::move(password);
    window->documentMetadata = document->metadata();
    window->setDocument(path, std::move(document));
    window->openedContent = content;
    window->show();

    const auto notice = interactiveContentNotice(content);
    if (!notice.isEmpty() && ViewerSettings::loadPreferences().warnOnOpen) {
        QMessageBox::warning(
            window, tr("PDF Export Warning"),
            notice + tr("\n\nSave As and PDF export omit annotations and interactive form fields. "
                        "Keep the original PDF to preserve them."));
    }
    return true;
}

void ViewerWindow::createEmptyWindow(Kind windowKind)
{
    auto *window = new ViewerWindow(windowKind);
    if (windowKind == Kind::Document)
        window->setDocument({}, {});
    window->show();
}

void ViewerWindow::savePdf(bool selectedOnly)
{
    if (!model || model->pageCount() == 0)
        return;
    auto contents = selectedOnly ? model->pageRefs(selectedPageIndexes())
                                 : model->allPages();
    if (contents.isEmpty())
        return;

    const bool creatingDocument = kind == Kind::Bucket || selectedOnly;
    if (!creatingDocument && modified &&
        ViewerSettings::loadPreferences().warnOnSave) {
        auto content = openedContent;
        for (const auto &page : contents) {
            if (content.annotations && content.formFields)
                break;
            const auto pageContent = page.document->pageInteractiveContent(page.index);
            content.annotations |= pageContent.annotations;
            content.formFields |= pageContent.formFields;
            content.scanIncomplete |= pageContent.scanIncomplete;
        }

        const auto notice = interactiveContentNotice(content);
        if (!notice.isEmpty()) {
            const auto answer = QMessageBox::warning(
                this, tr("Save Edited PDF?"),
                notice + tr("\n\nThe saved PDF will omit annotations and interactive form fields. Continue saving?"),
                QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer != QMessageBox::Save)
                return;
        }
    }

    QFileDialog dialog(this, creatingDocument ? tr("Create PDF") : tr("Save PDF As"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilter(tr("PDF documents (*.pdf)"));
    dialog.setDefaultSuffix(QStringLiteral("pdf"));
    dialog.selectFile(tr("Untitled.pdf"));
    if (dialog.exec() != QDialog::Accepted)
        return;
    const auto path = dialog.selectedFiles().value(0);
    if (path.isEmpty())
        return;

    const QFileInfo output(path);
    if (creatingDocument && output.exists() && !documentPath.isEmpty() &&
        output.canonicalFilePath() == QFileInfo(documentPath).canonicalFilePath()) {
        QMessageBox::warning(this, tr("Choose a Different File"),
                             tr("Save the selected pages to a different file to keep the source PDF."));
        return;
    }

    QString error;
    const auto metadata = creatingDocument ? PdfDocument::Metadata{} : documentMetadata;
    if (!PdfDocument::savePages(contents, path, metadata, documentPassword, error)) {
        QMessageBox::warning(this, tr("Could Not Save PDF"), error);
        return;
    }

    if (creatingDocument) {
        openDocument(path);
    } else {
        const QFileInfo info(path);
        ViewerSettings::rememberDocument(path);
        documentPath = info.absoluteFilePath();
        setWindowTitle(tr("%1 — PkPDF").arg(info.fileName()));
        fileStatus->setText(tr("File size: %1").arg(QLocale().formattedDataSize(info.size())));
        fileStatus->setToolTip(info.absoluteFilePath());
        openedContent = {};
        modified = false;
    }
}

void ViewerWindow::setDocument(const QString &path, std::unique_ptr<PdfDocument> document)
{
    model = new PageModel(std::move(document), this);
    model->setFacingPages(pages->currentPageLayout() == PageList::Layout::Facing);
    pages->setModel(model);
    setThumbnailZoom();
    pages->setEmptyText(kind == Kind::Bucket ? tr("Drop or paste PDF pages here.")
                                           : tr("This document has no pages. Drop or paste pages here."));
    connect(pages->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateStatus();
        emit pageStateChanged();
    });
    connect(model, &PageModel::layoutChanged, this, [this] {
        modified = true;
        updateDocumentState();
    });
    connect(model, &PageModel::rowsInserted, this, [this](const QModelIndex &, int first, int) {
        if (model->pageNumber(model->index(first)) > 0)
            modified = true;
        updateDocumentState();
    });
    connect(model, &PageModel::rowsAboutToBeRemoved, this, [this](const QModelIndex &, int first, int) {
        if (model->pageNumber(model->index(first)) > 0)
            modified = true;
    });
    connect(model, &PageModel::rowsRemoved, this, &ViewerWindow::updateDocumentState);

    if (!path.isEmpty()) {
        const QFileInfo info(path);
        documentPath = info.absoluteFilePath();
        setWindowTitle(tr("%1 — PkPDF").arg(info.fileName()));
        fileStatus->setText(tr("File size: %1").arg(QLocale().formattedDataSize(info.size())));
        fileStatus->setToolTip(info.absoluteFilePath());
    } else if (kind == Kind::Document) {
        setWindowTitle(tr("Untitled — PkPDF"));
    }

    welcome->hide();
    pages->show();
    updateDocumentState();
}

void ViewerWindow::updateDocumentState()
{
    thumbnailZoom->setEnabled(model->pageCount() > 0);
    if (!previewPanel->isHidden() && !previewPage.isValid())
        closePreview();
    else if (previewPage.isValid())
        preview->setAccessibleName(tr("Preview of page %1").arg(model->pageNumber(previewPage)));

    updateStatus();
    emit pageStateChanged();
}

void ViewerWindow::quitViewer()
{
    if (quitting)
        return;
    const QScopedValueRollback quitScope(quitting, true);
    const QScopedValueRollback discardScope(discardAllOnQuit, false);
    QApplication::closeAllWindows();
}

void ViewerWindow::closeEvent(QCloseEvent *event)
{
    if (discardAllOnQuit) {
        QMainWindow::closeEvent(event);
        return;
    }

    if (kind == Kind::Bucket && model->pageCount() > 0) {
        const auto answer = QMessageBox::warning(
            this, tr("Close Bucket?"), tr("Closing this bucket discards the pages in it."),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Discard) {
            event->ignore();
            return;
        }
    } else if (kind == Kind::Document && modified) {
        const bool canSave = model->pageCount() > 0;
        auto buttons = QMessageBox::Discard | QMessageBox::Cancel;
        if (canSave)
            buttons |= QMessageBox::Save;
        QMessageBox prompt(QMessageBox::Warning,
                           quitting ? tr("Quit PkPDF?") : tr("Close Document?"),
                           tr("This document has unsaved changes."), buttons, this);
        prompt.setDefaultButton(canSave ? QMessageBox::Save : QMessageBox::Cancel);
        QPushButton *forceQuit = nullptr;
        if (quitting) {
            forceQuit = prompt.addButton(tr("Force Quit"), QMessageBox::DestructiveRole);
            prompt.setInformativeText(tr("Force Quit discards unsaved changes and bucket contents in all windows."));
        }

        prompt.exec();
        if (forceQuit && prompt.clickedButton() == forceQuit) {
            discardAllOnQuit = true;
            QMainWindow::closeEvent(event);
            return;
        }
        const auto answer = prompt.standardButton(prompt.clickedButton());
        if (answer == QMessageBox::Save)
            savePdf();
        if (answer == QMessageBox::Cancel || answer == QMessageBox::NoButton ||
            (answer == QMessageBox::Save && modified)) {
            event->ignore();
            return;
        }
    }
    QMainWindow::closeEvent(event);
}

void ViewerWindow::setThumbnailZoom()
{
    const auto size = PageModel::baseThumbnailSize * (thumbnailZoom->checkedAction()->data().toInt() / 100.0);
    pages->setThumbnailSize(size);
    if (model)
        model->setThumbnailSize(size);
}

QModelIndexList ViewerWindow::selectedPageIndexes() const
{
    return model ? pages->selectionModel()->selectedIndexes() : QModelIndexList{};
}

void ViewerWindow::duplicateSelectedPages()
{
    const auto selection = selectedPageIndexes();
    int lastPage = 0;
    for (const auto &index : selection)
        lastPage = std::max(lastPage, model->pageNumber(index));
    if (lastPage > 0)
        model->insertPages(lastPage, model->pageRefs(selection));
}

void ViewerWindow::sendPagesToNewBucket(bool move)
{
    const auto selection = selectedPageIndexes();
    if (selection.isEmpty())
        return;
    const auto contents = model->pageRefs(selection);
    if (contents.isEmpty())
        return;

    auto *bucket = new ViewerWindow(Kind::Bucket);
    bucket->model->insertPages(0, contents);
    if (move)
        model->removePages(selection);
    bucket->show();
}

void ViewerWindow::moveSelectionToEnd(bool last)
{
    const auto selected = selectedPageIndexes();
    for (int row = last ? model->rowCount() - 1 : 0;
         row >= 0 && row < model->rowCount(); row += last ? -1 : 1) {
        const auto target = model->index(row);
        if (model->pageNumber(target) > 0 && !pages->selectionModel()->isSelected(target)) {
            model->reorder(selected, target, last ? PageModel::Placement::After
                                                  : PageModel::Placement::Before);
            const int firstPageRow = model->rowCount() - model->pageCount();
            pages->scrollTo(model->index(last ? model->rowCount() - 1 : firstPageRow));
            return;
        }
    }
}

void ViewerWindow::showPage(const QModelIndex &index)
{
    if (!model || model->pageNumber(index) == 0)
        return;
    const bool changedPage = previewPage != index;
    previewPage = index;
    if (changedPage)
        preview->setPage(model->pageReference(index));
    closePreviewAction->setEnabled(true);
    if (previewPanel->isHidden()) {
        previewPanel->show();
        const int documentWidth = previousDocumentWidth > 0 ? previousDocumentWidth : width() / 3;
        splitter->setSizes({documentWidth, width() - documentWidth});
    }
    renderPreview();
    if (changedPage) {
        previewScroll->horizontalScrollBar()->setValue(0);
        previewScroll->verticalScrollBar()->setValue(0);
    }
    updateStatus();
}

void ViewerWindow::closePreview()
{
    previousDocumentWidth = documentPanel->width();
    previewPage = QPersistentModelIndex();
    closePreviewAction->setEnabled(false);
    previewTimer->stop();
    previewPanel->hide();
    preview->setPage({});
    pages->setFocus();
    updateStatus();
}

bool ViewerWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::Wheel)
        return QMainWindow::eventFilter(watched, event);

    const bool overThumbnails = watched == pages->viewport();
    const bool overPreview = watched == preview || watched == previewScroll->viewport();
    if (!overThumbnails && !overPreview)
        return QMainWindow::eventFilter(watched, event);

    auto *zoom = overThumbnails ? thumbnailZoom : pageZoom;
    auto &delta = overThumbnails ? thumbnailWheelDelta : previewWheelDelta;
    auto *wheel = static_cast<QWheelEvent *>(event);
    if (!zoom->isEnabled() || wheel->modifiers() != Qt::ControlModifier) {
        delta = 0;
        return QMainWindow::eventFilter(watched, event);
    }

    if (wheel->phase() == Qt::ScrollBegin)
        delta = 0;
    constexpr int anglePerStep = 120;
    delta += wheel->angleDelta().y();
    const int steps = delta / anglePerStep;
    delta %= anglePerStep;
    stepZoom(zoom, steps);
    if (wheel->phase() == Qt::ScrollEnd)
        delta = 0;

    wheel->accept();
    return true;
}

void ViewerWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (previewPage.isValid())
        previewTimer->start();
}

void ViewerWindow::renderPreview()
{
    if (!previewPage.isValid())
        return;

    const auto ratio = previewScroll->devicePixelRatioF();
    const auto available = previewScroll->maximumViewportSize() - QSize(24, 24);
    const auto zoom = pageZoom->checkedAction()->data().toInt() / 100.0;
    const QSize renderSize = (available * (ratio * zoom)).boundedTo({4096, 4096});
    const int pageNumber = model->pageNumber(previewPage);
    preview->setAccessibleName(tr("Preview of page %1").arg(pageNumber));
    preview->renderPage(renderSize, ratio, tr("Could not display page %1.").arg(pageNumber));
}

void ViewerWindow::updateStatus()
{
    if (!model) {
        selectionStatus->setText(tr("No document open"));
        return;
    }

    const int total = model->pageCount();
    const auto selected = selectedPageIndexes();
    QString status = total == 1 ? tr("1 page") : tr("%1 pages").arg(total);
    status += tr("  ·  %1 selected").arg(selected.size());
    const auto contentSuffix = [this](const QModelIndex &index) {
        const auto content = model->interactiveContent(index);
        QString suffix;
        if (content.annotations)
            suffix += tr(", annotations");
        if (content.formFields)
            suffix += tr(", form fields");
        return suffix;
    };
    if (selected.size() == 1) {
        const auto &index = selected.first();
        const auto suffix = index == previewPage ? QString{} : contentSuffix(index);
        status += tr(" (page %1%2)").arg(QString::number(model->pageNumber(index)), suffix);
    }
    if (previewPage.isValid())
        status += tr("  ·  Viewing page %1%2")
                      .arg(QString::number(model->pageNumber(previewPage)), contentSuffix(previewPage));
    selectionStatus->setText(status);
}
