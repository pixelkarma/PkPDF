#include "viewer_window.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("PkPDF"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("View PDF pages and thumbnails."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("PDF files to open."),
                                 QStringLiteral("[pdf…]"));
    parser.process(app);

    auto *window = new ViewerWindow;
    for (const auto &path : parser.positionalArguments())
        window->openDocument(path);
    window->show();
    return app.exec();
}
