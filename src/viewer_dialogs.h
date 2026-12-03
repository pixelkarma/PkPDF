#pragma once

#include "pdf_document.h"
#include "viewer_settings.h"

#include <optional>

class QWidget;

namespace ViewerDialogs {

struct MetadataEdit {
    PdfDocument::Metadata fields;
    bool stripRequested;
};

std::optional<ViewerSettings::Preferences> editSettings(
    QWidget *parent, const ViewerSettings::Preferences &preferences);
std::optional<MetadataEdit> editMetadata(QWidget *parent, const PdfDocument::Metadata &metadata);

// An accepted empty password removes password protection.
std::optional<QByteArray> editPassword(QWidget *parent, bool isProtected);
std::optional<QByteArray> requestPassword(QWidget *parent, const QString &filename, bool retry);

std::optional<QStringList> orderMergeFiles(QWidget *parent, const QStringList &paths);

} // namespace ViewerDialogs
