#include <QApplication>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

#ifdef PACK_GUI_HAS_CORE
#include "pack_core.h"
#endif

int main(int argc, char **argv) {
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle(QStringLiteral("Sindre Pack"));

    auto *layout = new QVBoxLayout(&window);
    auto *status = new QLabel;
    status->setWordWrap(true);

#ifdef PACK_GUI_HAS_CORE
    status->setText(QStringLiteral("Core: %1\nBackends: %2\n\n"
                                   "Architecture skeleton only. No pack operation is enabled.")
                        .arg(QString::fromUtf8(pack_core_version()))
                        .arg(QString::fromUtf8(pack_core_backend_summary())));
#else
    status->setText(QStringLiteral(
        "Core: not linked\nBackends: SfxBackend / EnigmaBackend (interfaces only)\n\n"
        "Architecture skeleton only. No pack operation is enabled."));
#endif

    layout->addWidget(status);
    window.resize(560, 180);
    window.show();
    return app.exec();
}

