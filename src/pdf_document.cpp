#include "pdf_document.h"

#include <QFile>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QHash>
#include <utility>
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
#include <algorithm>
#include <cmath>

namespace {
struct Engine
{
    fz_context *context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);

    ~Engine() { fz_drop_context(context); }
};

std::shared_ptr<Engine> sharedEngine()
{
    static std::weak_ptr<Engine> current;
    auto engine = current.lock();
    if (!engine) {
        engine = std::make_shared<Engine>();
        current = engine;
    }
    return engine;
}
} // namespace

struct PdfDocument::State
{
    std::shared_ptr<Engine> engine = sharedEngine();
    fz_context *context = engine->context;
    fz_document *document = nullptr;
    int pages = 0;
    bool locked = false;
    QHash<int, InteractiveContent> pageContent;
};

struct PdfDocument::TextPage::State
{
    std::shared_ptr<Engine> engine;
    fz_stext_page *page = nullptr;
};

PdfDocument::TextPage::TextPage() : state(std::make_unique<State>()) {}

PdfDocument::TextPage::~TextPage()
{
    if (state->page)
        fz_drop_stext_page(state->engine->context, state->page);
}

PdfDocument::PdfDocument() : state(std::make_unique<State>()) {}

PdfDocument::~PdfDocument()
{
    if (state->context)
        fz_drop_document(state->context, state->document);
}

std::unique_ptr<PdfDocument> PdfDocument::open(const QString &path, QString &error)
{
    auto result = std::unique_ptr<PdfDocument>(new PdfDocument);
    auto &state = *result->state;
    if (!state.context) {
        error = QObject::tr("Could not initialize the PDF engine.");
        return {};
    }

    const auto filename = QFile::encodeName(path);
    fz_try(state.context) {
        fz_register_document_handlers(state.context);
        state.document = fz_open_document(state.context, filename.constData());
        if (!pdf_specifics(state.context, state.document))
            fz_throw(state.context, FZ_ERROR_GENERIC, "This file is not a PDF.");
        state.locked = fz_needs_password(state.context, state.document);
        if (!state.locked)
            state.pages = fz_count_pages(state.context, state.document);
    }
    fz_catch(state.context) {
        error = QString::fromUtf8(fz_caught_message(state.context));
        return {};
    }
    return result;
}

bool PdfDocument::needsPassword() const
{
    return state->locked;
}

bool PdfDocument::unlock(const QByteArray &password, QString &error)
{
    if (!state->locked)
        return true;

    auto *context = state->context;
    fz_try(context) {
        if (fz_authenticate_password(context, state->document, password.constData())) {
            state->pages = fz_count_pages(context, state->document);
            state->locked = false;
        }
    }
    fz_catch(context) {
        error = QString::fromUtf8(fz_caught_message(context));
        return false;
    }
    return !state->locked;
}

PdfDocument::Metadata PdfDocument::metadata() const
{
    Metadata result;
    if (state->locked)
        return result;

    auto *context = state->context;
    fz_var(result);
    fz_try(context) {
        auto *pdf = pdf_specifics(context, state->document);
        auto *info = pdf_dict_get(context, pdf_trailer(context, pdf), PDF_NAME(Info));
        const int count = pdf_dict_len(context, info);
        for (int index = 0; index < count; ++index) {
            const auto *key = pdf_to_name(context, pdf_dict_get_key(context, info, index));
            auto *object = pdf_dict_get_val(context, info, index);
            const char *value = nullptr;
            if (pdf_is_string(context, object))
                value = pdf_to_text_string(context, object);
            else if (pdf_is_name(context, object))
                value = pdf_to_name(context, object);
            if (value)
                result.insert(QString::fromUtf8(key), QString::fromUtf8(value));
        }
    }
    fz_catch(context) {
        return result;
    }
    return result;
}

int PdfDocument::pageCount() const
{
    return state->pages;
}

PdfDocument::InteractiveContent PdfDocument::interactiveContent() const
{
    auto *context = state->context;
    InteractiveContent result;
    fz_var(result);
    fz_try(context) {
        auto *pdf = pdf_specifics(context, state->document);
        auto *form = pdf_dict_getp(context, pdf_trailer(context, pdf), "Root/AcroForm");
        result.formFields =
            pdf_array_len(context, pdf_dict_get(context, form, PDF_NAME(Fields))) > 0 ||
            pdf_dict_get(context, form, PDF_NAME(XFA));
    }
    fz_catch(context) {
        result.scanIncomplete = true;
    }

    for (int index = 0; index < pageCount(); ++index) {
        const auto page = pageInteractiveContent(index);
        result.annotations |= page.annotations;
        result.formFields |= page.formFields;
        result.scanIncomplete |= page.scanIncomplete;
        if (result.annotations && result.formFields)
            break;
    }
    return result;
}

PdfDocument::InteractiveContent PdfDocument::pageInteractiveContent(int index) const
{
    if (index < 0 || index >= pageCount())
        return {};

    auto &cache = state->pageContent;
    if (const auto found = cache.constFind(index); found != cache.cend())
        return found.value();

    auto *context = state->context;
    InteractiveContent result;
    fz_var(result);
    fz_try(context) {
        auto *pdf = pdf_specifics(context, state->document);
        auto *page = pdf_lookup_page_obj(context, pdf, index);
        auto *annotations = pdf_dict_get(context, page, PDF_NAME(Annots));
        const int count = pdf_array_len(context, annotations);
        for (int item = 0; item < count; ++item) {
            auto *annotation = pdf_array_get(context, annotations, item);
            if (!pdf_is_dict(context, annotation))
                continue;

            auto *type = pdf_dict_get(context, annotation, PDF_NAME(Subtype));
            if (pdf_name_eq(context, type, PDF_NAME(Widget)))
                result.formFields = true;
            else
                result.annotations = true;

            if (result.annotations && result.formFields)
                break;
        }
    }
    fz_catch(context) {
        result.scanIncomplete = true;
    }
    cache.insert(index, result);
    return result;
}

std::unique_ptr<PdfDocument::TextPage> PdfDocument::textPage(int index) const
{
    if (index < 0 || index >= pageCount())
        return {};

    auto text = std::unique_ptr<TextPage>(new TextPage);
    text->state->engine = state->engine;
    auto *context = state->context;
    fz_try(context) {
        text->state->page = fz_new_stext_page_from_page_number(context, state->document, index, nullptr);
    }
    fz_catch(context) {
        return {};
    }
    return text;
}

QList<QPolygonF> PdfDocument::TextPage::selectionHighlights(QPointF start, QPointF end) const
{
    auto *context = state->engine->context;
    QList<fz_quad> quads(64);
    int count = 0;
    fz_var(count);
    while (true) {
        fz_try(context) {
            count = fz_highlight_selection(context, state->page,
                                           fz_make_point(start.x(), start.y()),
                                           fz_make_point(end.x(), end.y()),
                                           quads.data(), quads.size());
        }
        fz_catch(context) {
            return {};
        }
        if (count < quads.size() || quads.size() >= 65536)
            break;
        quads.resize(quads.size() * 2);
    }

    QList<QPolygonF> highlights;
    const auto point = [](fz_point value) { return QPointF(value.x, value.y); };
    for (qsizetype index = 0; index < qMin(count, quads.size()); ++index) {
        const auto &quad = quads.at(index);
        highlights.append(QPolygonF{point(quad.ul), point(quad.ur), point(quad.lr), point(quad.ll)});
    }
    return highlights;
}

QString PdfDocument::TextPage::selectedText(QPointF start, QPointF end) const
{
    auto *context = state->engine->context;
    char *text = nullptr;
    fz_var(text);
    fz_try(context) {
        text = fz_copy_selection(context, state->page,
                                 fz_make_point(start.x(), start.y()),
                                 fz_make_point(end.x(), end.y()), 0);
    }
    fz_catch(context) {
        return {};
    }

    const auto result = QString::fromUtf8(text);
    fz_free(context, text);
    return result;
}

QImage PdfDocument::renderPage(int index, QSize maximumSize, QTransform *pageToPixels) const
{
    if (index < 0 || index >= pageCount() || maximumSize.isEmpty())
        return {};

    auto *context = state->context;
    fz_page *page = nullptr;
    fz_pixmap *pixmap = nullptr;
    fz_var(page);
    fz_var(pixmap);
    float scale = 0;
    fz_var(scale);
    fz_try(context) {
        page = fz_load_page(context, state->document, index);
        const auto bounds = fz_bound_page(context, page);
        const float width = bounds.x1 - bounds.x0;
        const float height = bounds.y1 - bounds.y0;
        if (width > 0 && height > 0 && std::isfinite(width) && std::isfinite(height)) {
            scale = std::min(maximumSize.width() / width,
                                         maximumSize.height() / height);
            if (std::isfinite(scale))
                pixmap = fz_new_pixmap_from_page(context, page, fz_scale(scale, scale),
                                                 fz_device_rgb(context), 0);
        }
    }
    fz_always(context) {
        fz_drop_page(context, page);
    }
    fz_catch(context) {
        fz_drop_pixmap(context, pixmap);
        return {};
    }

    if (!pixmap)
        return {};
    if (pageToPixels) {
        *pageToPixels = QTransform(scale, 0, 0, scale,
                                   -fz_pixmap_x(context, pixmap), -fz_pixmap_y(context, pixmap));
    }
    const auto image = QImage(fz_pixmap_samples(context, pixmap),
                              fz_pixmap_width(context, pixmap),
                              fz_pixmap_height(context, pixmap),
                              fz_pixmap_stride(context, pixmap),
                              QImage::Format_RGB888).copy();
    fz_drop_pixmap(context, pixmap);
    return image;
}

bool PdfDocument::savePages(const QList<Page> &pages, const QString &path, const Metadata &metadata,
                            const QByteArray &password, QString &error)
{
    if (pages.isEmpty()) {
        error = QObject::tr("There are no pages to export.");
        return false;
    }

    pdf_write_options options = pdf_default_write_options;
    if (!password.isEmpty()) {
        if (password.size() > maximumPasswordBytes || password.contains(char{0})) {
            error = QObject::tr("The password must fit within 127 UTF-8 bytes.");
            return false;
        }
        options.do_encrypt = PDF_ENCRYPT_AES_256;
        options.permissions = PDF_PERM_PRINT | PDF_PERM_MODIFY | PDF_PERM_COPY | PDF_PERM_ANNOTATE |
                              PDF_PERM_FORM | PDF_PERM_ACCESSIBILITY | PDF_PERM_ASSEMBLE | PDF_PERM_PRINT_HQ;
        std::copy(password.cbegin(), password.cend(), options.upwd_utf8);
        std::copy(password.cbegin(), password.cend(), options.opwd_utf8);
    }

    QTemporaryFile temporary;
    if (!temporary.open()) {
        error = temporary.errorString();
        return false;
    }
    const auto filename = QFile::encodeName(temporary.fileName());
    temporary.close();

    auto *context = pages.first().document->state->context;
    pdf_document *destination = nullptr;
    QHash<PdfDocument *, pdf_graft_map *> maps;
    for (const auto &page : pages)
        maps.insert(page.document.get(), nullptr);
    fz_var(destination);
    const auto call = [&](auto operation) {
        fz_try(context) {
            operation();
        }
        fz_catch(context) {
            error = QString::fromUtf8(fz_caught_message(context));
            return false;
        }
        return true;
    };
    if (!call([&] { destination = pdf_create_document(context); }))
        return false;

    bool saved = true;
    for (const auto &page : pages) {
        auto *source = page.document.get();
        auto &map = maps[source];
        saved = call([&] {
            if (!map)
                map = pdf_new_graft_map(context, destination);
            pdf_graft_mapped_page(context, map, -1,
                                 pdf_specifics(context, source->state->document), page.index);
        });
        if (!saved)
            break;
    }
    if (saved && !metadata.isEmpty()) {
        pdf_obj *info = nullptr;
        saved = call([&] {
            auto *trailer = pdf_trailer(context, destination);
            pdf_dict_put_drop(context, trailer, PDF_NAME(Info),
                              pdf_add_new_dict(context, destination, metadata.size()));
            info = pdf_dict_get(context, trailer, PDF_NAME(Info));
        });
        for (auto entry = metadata.cbegin(); saved && entry != metadata.cend(); ++entry) {
            const auto key = entry.key().toUtf8();
            const auto value = entry.value().toUtf8();
            saved = call([&] {
                auto *object = key == "Trapped" && (value == "True" || value == "False" || value == "Unknown")
                    ? pdf_new_name(context, value.constData())
                    : pdf_new_text_string(context, value.constData());
                pdf_dict_puts_drop(context, info, key.constData(), object);
            });
        }
    }
    if (saved)
        saved = call([&] {
            pdf_save_document(context, destination, filename.constData(), &options);
        });
    for (auto *map : std::as_const(maps))
        pdf_drop_graft_map(context, map);
    pdf_drop_document(context, destination);
    if (!saved)
        return false;

    QFile input(temporary.fileName());
    QSaveFile output(path);
    if (!input.open(QIODevice::ReadOnly)) {
        error = input.errorString();
        return false;
    }
    if (!output.open(QIODevice::WriteOnly)) {
        error = output.errorString();
        return false;
    }
    while (!input.atEnd()) {
        const auto data = input.read(1024 * 1024);
        if (data.isEmpty() || output.write(data) != data.size()) {
            error = data.isEmpty() ? input.errorString() : output.errorString();
            return false;
        }
    }
    if (!output.commit()) {
        error = output.errorString();
        return false;
    }
    return true;
}
