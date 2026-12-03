#include "viewer_dialogs.h"

#include <QAction>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace ViewerDialogs {

std::optional<ViewerSettings::Preferences> editSettings(
    QWidget *parent, const ViewerSettings::Preferences &preferences)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Settings"));

    auto *layout = new QVBoxLayout(&dialog);
    auto *saveRecent = new QCheckBox(QObject::tr("Save recent documents"), &dialog);
    saveRecent->setChecked(preferences.saveRecentDocuments);
    layout->addWidget(saveRecent);

    auto *warnOnOpen = new QCheckBox(QObject::tr("Warn about annotations and form fields on open"), &dialog);
    warnOnOpen->setChecked(preferences.warnOnOpen);
    layout->addWidget(warnOnOpen);

    auto *warnOnSave = new QCheckBox(QObject::tr("Warn about annotations and form fields on save"), &dialog);
    warnOnSave->setChecked(preferences.warnOnSave);
    layout->addWidget(warnOnSave);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return ViewerSettings::Preferences{
        saveRecent->isChecked(), warnOnOpen->isChecked(), warnOnSave->isChecked()
    };
}

std::optional<MetadataEdit> editMetadata(QWidget *parent, const PdfDocument::Metadata &metadata)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Edit PDF Metadata"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *fields = new QTableWidget(0, 2, &dialog);
    fields->setHorizontalHeaderLabels({QObject::tr("Field"), QObject::tr("Value")});
    fields->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    fields->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    fields->verticalHeader()->hide();
    fields->setSelectionBehavior(QAbstractItemView::SelectRows);
    fields->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(fields);

    const auto addField = [fields](const QString &name, const QString &value) {
        const int row = fields->rowCount();
        fields->insertRow(row);
        fields->setItem(row, 0, new QTableWidgetItem(name));
        fields->setItem(row, 1, new QTableWidgetItem(value));
    };
    for (auto field = metadata.cbegin(); field != metadata.cend(); ++field)
        addField(field.key(), field.value());

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *add = buttons->addButton(QObject::tr("Add"), QDialogButtonBox::ActionRole);
    auto *remove = buttons->addButton(QObject::tr("Remove"), QDialogButtonBox::ActionRole);
    auto *strip = buttons->addButton(QObject::tr("Strip All"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&] {
        addField({}, {});
        auto *name = fields->item(fields->rowCount() - 1, 0);
        fields->setCurrentItem(name);
        fields->editItem(name);
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [fields] {
        auto rows = fields->selectionModel()->selectedRows();
        std::sort(rows.begin(), rows.end(), [](const auto &left, const auto &right) {
            return left.row() > right.row();
        });
        for (const auto &row : rows)
            fields->removeRow(row.row());
    });
    bool stripRequested = false;
    QObject::connect(strip, &QPushButton::clicked, &dialog, [&] {
        fields->setRowCount(0);
        stripRequested = true;
    });

    PdfDocument::Metadata edited;
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        edited.clear();
        for (int row = 0; row < fields->rowCount(); ++row) {
            const auto name = fields->item(row, 0)->text();
            const auto value = fields->item(row, 1)->text();
            if (name.trimmed().isEmpty() || edited.contains(name) ||
                name.contains(QChar::Null) || value.contains(QChar::Null)) {
                QMessageBox::warning(&dialog, QObject::tr("Invalid Metadata Field"),
                                     QObject::tr("Each field needs a unique name. Names and values cannot contain null characters."));
                fields->setCurrentCell(row, 0);
                return;
            }
            edited.insert(name, value);
        }
        dialog.accept();
    });

    dialog.resize(560, 390);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return MetadataEdit{std::move(edited), stripRequested};
}

std::optional<QByteArray> editPassword(QWidget *parent, bool isProtected)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Password Protection"));
    auto *layout = new QFormLayout(&dialog);
    auto *password = new QLineEdit(&dialog);
    auto *confirmation = new QLineEdit(&dialog);
    password->setEchoMode(QLineEdit::Password);
    confirmation->setEchoMode(QLineEdit::Password);
    layout->addRow(QObject::tr("New password"), password);
    layout->addRow(QObject::tr("Confirm password"), confirmation);
    layout->addRow(new QLabel(QObject::tr("Password changes take effect when you save the PDF."), &dialog));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    QByteArray newPassword;
    if (isProtected) {
        auto *remove = buttons->addButton(QObject::tr("Remove Password"), QDialogButtonBox::ActionRole);
        QObject::connect(remove, &QPushButton::clicked, &dialog, &QDialog::accept);
    }
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (password->text() != confirmation->text()) {
            QMessageBox::warning(&dialog, QObject::tr("Passwords Do Not Match"),
                                 QObject::tr("Enter the same password in both fields."));
            confirmation->setFocus();
            return;
        }

        const auto candidate = password->text().toUtf8();
        if (candidate.isEmpty() || candidate.size() > PdfDocument::maximumPasswordBytes ||
            candidate.contains(char{0})) {
            QMessageBox::warning(&dialog, QObject::tr("Invalid Password"),
                                 QObject::tr("Enter a non-empty password of at most 127 UTF-8 bytes."));
            password->setFocus();
            return;
        }

        newPassword = candidate;
        dialog.accept();
    });

    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return newPassword;
}

std::optional<QByteArray> requestPassword(QWidget *parent, const QString &filename, bool retry)
{
    const auto label = retry ? QObject::tr("Incorrect password. Try again for %1.").arg(filename)
                             : QObject::tr("Enter the password for %1.").arg(filename);
    bool accepted = false;
    const auto password = QInputDialog::getText(
        parent, QObject::tr("PDF Password"), label, QLineEdit::Password, {}, &accepted);
    if (!accepted)
        return std::nullopt;
    return password.toUtf8();
}

std::optional<QStringList> orderMergeFiles(QWidget *parent, const QStringList &paths)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Merge PDFs"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QObject::tr("Drag the PDFs into the order you want to insert them."), &dialog));

    auto *files = new QListWidget(&dialog);
    files->setAccessibleName(QObject::tr("PDFs in insertion order"));
    files->setDragDropMode(QAbstractItemView::InternalMove);
    files->setDragDropOverwriteMode(false);
    for (const auto &path : paths) {
        auto *item = new QListWidgetItem(QFileInfo(path).fileName(), files);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
    }

    const auto addMoveShortcut = [files](Qt::Key key, int direction) {
        auto *action = new QAction(files);
        action->setShortcut(QKeySequence(QKeyCombination(Qt::AltModifier, key)));
        action->setShortcutContext(Qt::WidgetShortcut);
        files->addAction(action);
        QObject::connect(action, &QAction::triggered, files, [files, direction] {
            const int row = files->currentRow();
            const int next = row + direction;
            if (row < 0 || next < 0 || next >= files->count())
                return;
            files->insertItem(next, files->takeItem(row));
            files->setCurrentRow(next);
        });
    };
    addMoveShortcut(Qt::Key_Up, -1);
    addMoveShortcut(Qt::Key_Down, 1);
    files->setCurrentRow(0);
    layout->addWidget(files);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    buttons->addButton(QObject::tr("Insert"), QDialogButtonBox::AcceptRole);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(500, 340);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;

    QStringList orderedPaths;
    for (int row = 0; row < files->count(); ++row)
        orderedPaths.append(files->item(row)->data(Qt::UserRole).toString());
    return orderedPaths;
}

} // namespace ViewerDialogs
