#include "viewer_window.h"

#include "page_list.h"
#include "page_model.h"
#include "viewer_settings.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QMenuBar>
#include <initializer_list>

void ViewerWindow::createMenus()
{
    auto *bucketExport = createFileMenu();
    if (kind == Kind::Document)
        createDocumentMenu();
    createPagesMenu(bucketExport);
    if (kind == Kind::Document)
        createViewMenu();
}

QAction *ViewerWindow::createFileMenu()
{
    auto *fileMenu = menuBar()->addMenu(tr("&File"));
    if (kind == Kind::Document) {
        auto *open = fileMenu->addAction(tr("&Open…"));
        open->setShortcuts(QKeySequence::Open);
        connect(open, &QAction::triggered, this, &ViewerWindow::chooseDocuments);
        addRecentMenu(fileMenu);
        fileMenu->addSeparator();

        auto *newDocument = fileMenu->addAction(tr("&New Empty Document"));
        newDocument->setShortcuts(QKeySequence::New);
        connect(newDocument, &QAction::triggered, this, [this] {
            createEmptyWindow(Kind::Document);
        });
    }
    auto *newBucket = fileMenu->addAction(tr("New &Bucket"));
    connect(newBucket, &QAction::triggered, this, [this] {
        createEmptyWindow(Kind::Bucket);
    });

    auto *save = fileMenu->addAction(kind == Kind::Bucket ? tr("Create Document…") : tr("Save As…"));
    if (kind == Kind::Document)
        save->setShortcuts(QKeySequence::SaveAs);
    connect(save, &QAction::triggered, this, [this] { savePdf(); });

    QAction *exportSelection = nullptr;
    if (kind == Kind::Bucket) {
        exportSelection = fileMenu->addAction(tr("Create Document from Selection…"));
        connect(exportSelection, &QAction::triggered, this, [this] { savePdf(true); });
    }
    const auto updateFileActions = [this, save, exportSelection] {
        save->setEnabled(model && model->pageCount() > 0);
        if (exportSelection)
            exportSelection->setEnabled(!selectedPageIndexes().isEmpty());
    };
    updateFileActions();
    connect(fileMenu, &QMenu::aboutToShow, this, updateFileActions);
    connect(this, &ViewerWindow::pageStateChanged, this, updateFileActions);

    fileMenu->addSeparator();
    if (kind == Kind::Document) {
        auto *settings = fileMenu->addAction(tr("&Settings…"));
        settings->setMenuRole(QAction::NoRole);
        settings->setShortcut(QKeySequence(QKeyCombination(Qt::ControlModifier, Qt::Key_Comma)));
        connect(settings, &QAction::triggered, this, &ViewerWindow::showSettings);
    }
    auto *close = new QAction(tr("&Close Window"), this);
    close->setShortcuts(QKeySequence::Close);
    connect(close, &QAction::triggered, this, &QWidget::close);
    fileMenu->addAction(close);
    auto *quit = fileMenu->addAction(tr("&Quit"));
    quit->setShortcuts(QKeySequence::Quit);
    quit->setMenuRole(QAction::QuitRole);
    connect(quit, &QAction::triggered, this, &ViewerWindow::quitViewer);

    return exportSelection;
}

void ViewerWindow::addRecentMenu(QMenu *fileMenu)
{
    auto *recentMenu = fileMenu->addMenu(tr("Open &Recent"));
    recentMenu->setToolTipsVisible(true);
    const auto updateRecentVisibility = [recentMenu] {
        recentMenu->menuAction()->setVisible(ViewerSettings::loadPreferences().saveRecentDocuments);
    };
    updateRecentVisibility();
    connect(fileMenu, &QMenu::aboutToShow, this, updateRecentVisibility);
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu] {
        recentMenu->clear();
        const auto paths = ViewerSettings::recentDocuments();
        for (const auto &path : paths) {
            auto label = QFileInfo(path).fileName();
            label.replace(QStringLiteral("&"), QStringLiteral("&&"));
            auto *entry = recentMenu->addAction(label);
            entry->setToolTip(QDir::toNativeSeparators(path));
            connect(entry, &QAction::triggered, this, [this, path] { openDocument(path); });
        }
        if (paths.isEmpty())
            recentMenu->addAction(tr("No Recent Documents"))->setEnabled(false);
        recentMenu->addSeparator();
        auto *clear = recentMenu->addAction(tr("Clear Recent Documents"));
        clear->setEnabled(!paths.isEmpty());
        connect(clear, &QAction::triggered, this, ViewerSettings::clearRecentDocuments);
    });
}

void ViewerWindow::createDocumentMenu()
{
    auto *menu = menuBar()->addMenu(tr("&Document"));
    auto *merge = menu->addAction(tr("Merge PDFs…"));
    auto *metadata = menu->addAction(tr("Edit Metadata…"));
    auto *password = menu->addAction(tr("Password Protection…"));
    connect(merge, &QAction::triggered, this, &ViewerWindow::mergePdfs);
    connect(metadata, &QAction::triggered, this, &ViewerWindow::editMetadata);
    connect(password, &QAction::triggered, this, &ViewerWindow::editPassword);

    const auto update = [this, merge, metadata, password] {
        for (auto *action : {merge, metadata, password})
            action->setEnabled(model != nullptr);
    };
    update();
    connect(this, &ViewerWindow::pageStateChanged, menu, update);
    menu->addAction(tr("Compress PDF…"))->setEnabled(false);
    menu->addSeparator();
    menu->addAction(tr("Coming soon"))->setEnabled(false);
}

void ViewerWindow::createPagesMenu(QAction *bucketExport)
{
    auto *menu = menuBar()->addMenu(tr("&Pages"));
    addSelectionEditingActions(menu);

    menu->addSeparator();
    auto *previewSelected = menu->addAction(tr("Open Preview"));
    connect(previewSelected, &QAction::triggered, this, [this] {
        const auto selected = selectedPageIndexes();
        if (selected.size() == 1)
            showPage(selected.first());
    });
    const auto updatePreviewAction = [this, previewSelected] {
        previewSelected->setEnabled(selectedPageIndexes().size() == 1);
    };
    updatePreviewAction();
    connect(this, &ViewerWindow::pageStateChanged, previewSelected, updatePreviewAction);

    if (kind == Kind::Document)
        addDocumentPageActions(menu);
    else
        menu->addAction(closePreviewAction);

    createPageContextMenu(menu, bucketExport);
    if (kind == Kind::Document)
        addPreviewToolsMenu(menu);
}

void ViewerWindow::addSelectionEditingActions(QMenu *menu)
{
    auto *cut = menu->addAction(tr("Cu&t"));
    cut->setShortcuts(QKeySequence::Cut);
    connect(cut, &QAction::triggered, this, [this] { pages->copySelection(true); });

    auto *copy = menu->addAction(tr("&Copy"));
    copy->setShortcuts(QKeySequence::Copy);
    connect(copy, &QAction::triggered, this, [this] { pages->copySelection(false); });

    auto *paste = menu->addAction(tr("&Paste"));
    paste->setShortcuts(QKeySequence::Paste);
    connect(paste, &QAction::triggered, pages, &PageList::pastePages);

    auto *remove = menu->addAction(tr("Remove Selected Pages"));
    remove->setShortcuts({QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace)});
    remove->setAutoRepeat(false);
    connect(remove, &QAction::triggered, this, [this] {
        if (model)
            model->removePages(selectedPageIndexes());
    });

    const auto update = [this, cut, copy, paste, remove] {
        const bool hasSelection = !selectedPageIndexes().isEmpty();
        cut->setEnabled(hasSelection);
        copy->setEnabled(hasSelection);
        paste->setEnabled(pages->canPaste());
        remove->setEnabled(hasSelection);
    };
    update();
    connect(this, &ViewerWindow::pageStateChanged, menu, update);
    connect(QApplication::clipboard(), &QClipboard::dataChanged, menu, update);
}

void ViewerWindow::addDocumentPageActions(QMenu *menu)
{
    auto *moveFirst = menu->addAction(tr("Move to Start"));
    auto *moveLast = menu->addAction(tr("Move to End"));
    connect(moveFirst, &QAction::triggered, this, [this] { moveSelectionToEnd(false); });
    connect(moveLast, &QAction::triggered, this, [this] { moveSelectionToEnd(true); });

    menu->addSeparator();
    auto *extract = menu->addAction(tr("Extract Selected Pages…"));
    auto *duplicate = menu->addAction(tr("Duplicate Selected Pages"));
    auto *insert = menu->addAction(tr("Insert from File…"));
    connect(extract, &QAction::triggered, this, [this] { savePdf(true); });
    connect(duplicate, &QAction::triggered, this, &ViewerWindow::duplicateSelectedPages);
    connect(insert, &QAction::triggered, this, &ViewerWindow::insertFromFile);

    const auto update = [this, moveFirst, moveLast, extract, duplicate, insert] {
        const auto count = selectedPageIndexes().size();
        const bool canMove = model && count > 0 && count < model->pageCount();
        moveFirst->setEnabled(canMove);
        moveLast->setEnabled(canMove);
        extract->setEnabled(count > 0);
        duplicate->setEnabled(count > 0);
        insert->setEnabled(model != nullptr);
    };
    update();
    connect(this, &ViewerWindow::pageStateChanged, menu, update);
}

void ViewerWindow::createPageContextMenu(QMenu *pagesMenu, QAction *bucketExport)
{
    auto *menu = new QMenu(pages);
    menu->addActions(pagesMenu->actions());
    menu->addSeparator();

    if (kind == Kind::Bucket) {
        menu->addAction(bucketExport);
    } else {
        auto *copyToBucket = menu->addAction(tr("Copy to New Bucket"));
        auto *moveToBucket = menu->addAction(tr("Move to New Bucket"));
        connect(copyToBucket, &QAction::triggered, this, [this] { sendPagesToNewBucket(false); });
        connect(moveToBucket, &QAction::triggered, this, [this] { sendPagesToNewBucket(true); });

        menu->addSeparator();
        auto *createDocument = menu->addAction(tr("Create Document from Selection…"));
        connect(createDocument, &QAction::triggered, this, [this] { savePdf(true); });
        connect(menu, &QMenu::aboutToShow, this, [this, copyToBucket, moveToBucket, createDocument] {
            const bool hasSelection = !selectedPageIndexes().isEmpty();
            for (auto *action : {copyToBucket, moveToBucket, createDocument})
                action->setEnabled(hasSelection);
        });
    }

    pages->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pages, &QWidget::customContextMenuRequested, this, [this, menu](const QPoint &position) {
        if (!model)
            return;
        const auto target = pages->indexAt(position);
        auto *selection = pages->selectionModel();
        if (target.flags().testFlag(Qt::ItemIsSelectable) && !selection->isSelected(target))
            selection->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
        menu->exec(pages->viewport()->mapToGlobal(position));
    });
}

void ViewerWindow::addPreviewToolsMenu(QMenu *selectionMenu)
{
    auto *previewTools = selectionMenu->addMenu(tr("Preview Page"));
    for (const auto &text : {tr("Rotate Left"), tr("Rotate Right"), tr("Crop…"),
                             tr("Annotate…"), tr("Redact…"), tr("Add Watermark…"),
                             tr("Export as Image…")})
        previewTools->addAction(text)->setEnabled(false);
    previewTools->addSeparator();
    previewTools->addAction(tr("Coming soon"))->setEnabled(false);
}

void ViewerWindow::createViewMenu()
{
    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    auto *layouts = new QActionGroup(viewMenu);
    const auto addLayout = [this, viewMenu, layouts](const QString &label, PageList::Layout mode) {
        auto *action = viewMenu->addAction(label);
        action->setCheckable(true);
        layouts->addAction(action);
        action->setChecked(pages->currentPageLayout() == mode);
        connect(action, &QAction::triggered, this, [this, mode] {
            pages->setPageLayout(mode);
            if (model) {
                model->setFacingPages(mode == PageList::Layout::Facing);
                updateStatus();
            }
        });
    };
    addLayout(tr("Grid"), PageList::Layout::Grid);
    addLayout(tr("Single Pages"), PageList::Layout::Single);
    addLayout(tr("Facing Pages"), PageList::Layout::Facing);
    viewMenu->addSeparator();
    viewMenu->addMenu(tr("Thumbnail Zoom"))->addActions(thumbnailZoom->actions());
    viewMenu->addMenu(tr("Preview Zoom"))->addActions(pageZoom->actions());
    const auto addZoomAction = [this, viewMenu](const QString &label,
                                                const QList<QKeySequence> &shortcuts, int steps) {
        auto *action = viewMenu->addAction(label);
        action->setShortcuts(shortcuts);
        connect(action, &QAction::triggered, this, [this, steps] {
            zoomActivePanel(steps);
        });
    };

    auto zoomInKeys = QKeySequence::keyBindings(QKeySequence::ZoomIn);
    const QKeySequence equals(QKeyCombination(Qt::ControlModifier, Qt::Key_Equal));
    if (!zoomInKeys.contains(equals))
        zoomInKeys.append(equals);
    addZoomAction(tr("Zoom In"), zoomInKeys, 1);
    addZoomAction(tr("Zoom Out"), QKeySequence::keyBindings(QKeySequence::ZoomOut), -1);
    viewMenu->addSeparator();
    viewMenu->addAction(closePreviewAction);
}
