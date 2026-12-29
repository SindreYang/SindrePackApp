#include "pack_core.hpp"

#include <QApplication>
#include <QJsonArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSettings>
#include <QSplashScreen>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QGridLayout>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QWidget>
#include <QElapsedTimer>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

using sindre::pack::PackRequest;

class PathDropEdit final : public QLineEdit {
public:
    explicit PathDropEdit(bool directoryOnly, QWidget *parent = nullptr)
        : QLineEdit(parent), directoryOnly_(directoryOnly) {
        setAcceptDrops(true);
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override {
        if (event->mimeData()->hasUrls()) event->acceptProposedAction();
        else QLineEdit::dragEnterEvent(event);
    }

    void dropEvent(QDropEvent *event) override {
        if (!event->mimeData()->hasUrls() || event->mimeData()->urls().isEmpty()) {
            QLineEdit::dropEvent(event);
            return;
        }
        const auto localPath = event->mimeData()->urls().first().toLocalFile();
        if (localPath.isEmpty() || (directoryOnly_ && !QDir(localPath).exists())) return;
        setText(localPath);
        event->acceptProposedAction();
    }

private:
    bool directoryOnly_;
};

static QLineEdit *pathRow(QFormLayout *form, QWidget *parent, const QString &label,
                          const QString &placeholder, bool directory) {
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *edit = new PathDropEdit(directory, row);
    edit->setPlaceholderText(placeholder);
    auto *button = new QPushButton(QStringLiteral("选择"), row);
    QObject::connect(button, &QPushButton::clicked, row, [edit, directory, row] {
        const auto value = directory ? QFileDialog::getExistingDirectory(row, QStringLiteral("选择目录"))
                                     : QFileDialog::getOpenFileName(row, QStringLiteral("选择文件"));
        if (!value.isEmpty()) edit->setText(value);
    });
    layout->addWidget(edit, 1);
    layout->addWidget(button);
    form->addRow(label, row);
    return edit;
}

static QCheckBox *check(QLayout *layout, QWidget *parent, const QString &text,
                        int row, int column) {
    auto *box = new QCheckBox(text, parent);
    if (auto *grid = qobject_cast<QGridLayout *>(layout)) grid->addWidget(box, row, column);
    return box;
}

static QComboBox *comboRow(QFormLayout *form, QWidget *parent, const QString &label,
                           const QStringList &items) {
    auto *combo = new QComboBox(parent);
    combo->addItems(items);
    form->addRow(label, combo);
    return combo;
}

static QLineEdit *textRow(QFormLayout *form, QWidget *parent, const QString &label,
                          const QString &placeholder) {
    auto *edit = new QLineEdit(parent);
    edit->setPlaceholderText(placeholder);
    form->addRow(label, edit);
    return edit;
}

static QLineEdit *fileFeatureRow(QFormLayout *form, QWidget *parent, const QString &label,
                                 const QString &placeholder, const QString &buttonText) {
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *edit = new PathDropEdit(false, row);
    edit->setPlaceholderText(placeholder);
    auto *button = new QPushButton(buttonText, row);
    QObject::connect(button, &QPushButton::clicked, row, [edit, row] {
        const auto value = QFileDialog::getOpenFileName(row, QStringLiteral("选择文件"));
        if (!value.isEmpty()) edit->setText(value);
    });
    layout->addWidget(edit, 1);
    layout->addWidget(button);
    form->addRow(label, row);
    return edit;
}

static void showManageDialog(QWidget *owner) {
    QDialog dialog(owner);
    dialog.setWindowTitle(QStringLiteral("提取 / 修改 / 创建单文件"));
    dialog.resize(700, 470);
    auto *root = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *packageEdit = new QLineEdit(&dialog);
    auto *outputEdit = new QLineEdit(&dialog);
    auto *passwordEdit = new QLineEdit(&dialog);
    passwordEdit->setEchoMode(QLineEdit::Password);
    auto *packageRow = new QWidget(&dialog);
    auto *packageLayout = new QHBoxLayout(packageRow);
    packageLayout->setContentsMargins(0, 0, 0, 0);
    packageLayout->addWidget(packageEdit, 1);
    auto *packageBrowse = new QPushButton(QStringLiteral("选择"), packageRow);
    packageLayout->addWidget(packageBrowse);
    auto *outputRow = new QWidget(&dialog);
    auto *outputLayout = new QHBoxLayout(outputRow);
    outputLayout->setContentsMargins(0, 0, 0, 0);
    outputLayout->addWidget(outputEdit, 1);
    auto *outputBrowse = new QPushButton(QStringLiteral("选择"), outputRow);
    outputLayout->addWidget(outputBrowse);
    form->addRow(QStringLiteral("单文件"), packageRow);
    form->addRow(QStringLiteral("输出文件"), outputRow);
    form->addRow(QStringLiteral("提取密码"), passwordEdit);
    root->addLayout(form);
    auto *log = new QPlainTextEdit(&dialog);
    log->setReadOnly(true);
    log->setPlaceholderText(QStringLiteral("操作结果会显示在这里"));
    root->addWidget(log, 1);
    auto *actions = new QHBoxLayout;
    auto *extract = new QPushButton(QStringLiteral("提取"), &dialog);
    auto *modify = new QPushButton(QStringLiteral("修改 / 创建"), &dialog);
    auto *close = new QPushButton(QStringLiteral("关闭"), &dialog);
    actions->addWidget(extract);
    actions->addWidget(modify);
    actions->addStretch();
    actions->addWidget(close);
    root->addLayout(actions);

    QObject::connect(packageBrowse, &QPushButton::clicked, &dialog, [&] {
        const auto value = QFileDialog::getOpenFileName(&dialog, QStringLiteral("选择单文件"), QString(), QStringLiteral("可执行文件 (*.exe)"));
        if (!value.isEmpty()) packageEdit->setText(value);
    });
    QObject::connect(outputBrowse, &QPushButton::clicked, &dialog, [&] {
        const auto value = QFileDialog::getSaveFileName(&dialog, QStringLiteral("选择输出文件"), QStringLiteral("modified.exe"), QStringLiteral("可执行文件 (*.exe)"));
        if (!value.isEmpty()) outputEdit->setText(value);
    });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);

    auto extractToTemp = [&](QTemporaryDir &temp, std::wstring &entry, std::wstring &archivePassword) {
        if (packageEdit->text().isEmpty()) {
            log->setPlainText(QStringLiteral("请先选择要处理的单文件。"));
            return false;
        }
        std::wstring error;
        if (!sindre::pack::extract_sfx_payload(packageEdit->text().toStdWString(), temp.path().toStdWString(), entry, archivePassword, error)) {
            log->setPlainText(QString::fromStdWString(error));
            return false;
        }
        return true;
    };
    QObject::connect(extract, &QPushButton::clicked, &dialog, [&] {
        const auto destination = QFileDialog::getExistingDirectory(&dialog, QStringLiteral("选择提取目录"));
        if (destination.isEmpty() || packageEdit->text().isEmpty()) return;
        std::wstring entry;
        std::wstring archivePassword;
        std::wstring error;
        if (!sindre::pack::extract_sfx_payload(packageEdit->text().toStdWString(), destination.toStdWString(), entry, archivePassword, error))
            log->setPlainText(QString::fromStdWString(error));
        else
            log->setPlainText(QStringLiteral("提取完成\n入口文件：") + QString::fromStdWString(entry));
    });
    QObject::connect(modify, &QPushButton::clicked, &dialog, [&] {
        QTemporaryDir temp;
        std::wstring entry;
        std::wstring archivePassword;
        if (!extractToTemp(temp, entry, archivePassword)) return;
        auto output = outputEdit->text();
        if (output.isEmpty()) output = packageEdit->text() + QStringLiteral(".modified.exe");
        PackRequest request;
        request.source_dir = temp.path().toStdWString();
        request.entry_point = entry;
        request.output_exe = output.toStdWString();
        request.compression = L"7z";
        request.compression_level = L"标准压缩";
        request.packer = L"不加壳";
        request.archive_password = passwordEdit->text().isEmpty() ? archivePassword : passwordEdit->text().toStdWString();
        const auto result = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx)->pack(request);
        if (!result.ok) log->setPlainText(QString::fromStdWString(result.error));
        else log->setPlainText(QStringLiteral("单文件已创建：\n") + output);
    });
    dialog.exec();
}

static void setShellRegistration(bool enabled) {
    QSettings registry(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
    const QString application = QCoreApplication::applicationFilePath().replace('/', '\\');
    const QString command = QStringLiteral("\"") + application + QStringLiteral("\" \"%1\"");
    const QStringList roots = {QStringLiteral("Directory/shell/SindrePackApp"), QStringLiteral("* /shell/SindrePackApp").replace(' ', QString())};
    for (const auto &root : roots) {
        if (!enabled) {
            registry.remove(root);
            continue;
        }
        registry.setValue(root + QStringLiteral("/."), QStringLiteral("使用 Sindre Pack 打包"));
        registry.setValue(root + QStringLiteral("/command/."), command);
    }
    registry.sync();
}

static int runCommandLinePack(const QStringList &arguments) {
    if (arguments.size() < 5 || arguments.at(1) != QStringLiteral("--pack")) return 2;
    PackRequest request;
    request.source_dir = arguments.at(2).toStdWString();
    auto entry = std::filesystem::path(arguments.at(3).toStdWString());
    if (entry.is_absolute()) {
        std::error_code relativeError;
        entry = std::filesystem::relative(entry, request.source_dir, relativeError);
        if (relativeError) entry = entry.filename();
    }
    request.entry_point = entry.lexically_normal();
    request.output_exe = arguments.at(4).toStdWString();
    request.compression = L"7z";
    request.compression_level = L"标准压缩";
    request.packer = L"不加壳";
    for (int i = 5; i < arguments.size(); ++i) {
        const auto option = arguments.at(i);
        if (option == QStringLiteral("--store")) request.compression = L"store";
        else if (option == QStringLiteral("--hidden")) request.hidden_run = true;
        else if (option == QStringLiteral("--no-run")) request.execute_entry = false;
        else if (option == QStringLiteral("--admin")) request.request_admin = true;
        else if (option == QStringLiteral("--startup")) request.run_at_startup = true;
        else if (option == QStringLiteral("--no-wait")) request.no_wait = true;
        else if (option == QStringLiteral("--protect")) request.protect_modification = true;
        else if (option == QStringLiteral("--password") && i + 1 < arguments.size()) request.archive_password = arguments.at(++i).toStdWString();
    }
    const auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
    std::wstring error;
    if (!backend->validate(request, error)) return 3;
    return backend->pack(request).ok ? 0 : 4;
}

static void showSplashCallback(const std::filesystem::path &path, int seconds) {
    if (seconds <= 0) return;
    QPixmap image(QString::fromStdWString(path.wstring()));
    if (image.isNull()) return;
    QSplashScreen splash(image);
    splash.setWindowFlag(Qt::WindowStaysOnTopHint, true);
    splash.show();
    QCoreApplication::processEvents();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < seconds * 1000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        QThread::msleep(15);
    }
    splash.close();
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setStyle(QStringLiteral("Fusion"));
    app.setApplicationName(QStringLiteral("Sindre PackApp"));
    const auto sfxStub = QCoreApplication::applicationDirPath() + QStringLiteral("/sindre-pack-sfx-runner.exe");
    sindre::pack::set_sfx_stub_path(sfxStub.toStdWString());
    sindre::pack::set_splash_callback(showSplashCallback);
    const auto commandLine = app.arguments();
    if (commandLine.size() > 1 && commandLine.at(1) == QStringLiteral("--pack"))
        return runCommandLinePack(commandLine);
    int embeddedExitCode = 0;
    std::wstring embeddedError;
    if (sindre::pack::try_run_embedded_sfx(embeddedExitCode, embeddedError)) {
        if (!embeddedError.empty()) {
            QMessageBox::critical(nullptr, QStringLiteral("单文件运行失败"), QString::fromStdWString(embeddedError));
            return 1;
        }
        return embeddedExitCode;
    }
    app.setStyleSheet(QStringLiteral(
        "QWidget { font-family: 'Microsoft YaHei'; font-size: 10pt; color: #17324d; }"
        "QMainWindow, QWidget { background: #f5f7fa; }"
        "QLabel, QCheckBox { background-color: transparent; }"
        "QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid #91a0b1; border-radius: 4px; background: white; }"
        "QCheckBox::indicator:hover { border-color: #2672ec; }"
        "QCheckBox::indicator:checked { background: #2868e8; border-color: #2868e8; }"
        "QGroupBox { background: white; border: 1px solid #d9e2ec; border-radius: 12px; margin-top: 12px; padding: 18px 14px 14px; font-weight: 600; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 14px; padding: 0 5px; color: #284b70; background: #f5f7fa; }"
        "QLineEdit, QComboBox { background: white; border: 1px solid #c8d5e3; border-radius: 8px; padding: 8px 10px; min-height: 20px; }"
        "QLineEdit:focus, QComboBox:focus { border: 2px solid #2672ec; }"
        "QPushButton { background: white; border: 1px solid #c8d5e3; border-radius: 8px; padding: 8px 16px; }"
        "QPushButton:hover { border-color: #2672ec; background: #f0f6ff; }"
        "QPushButton#primary { background: #2868e8; color: white; border: none; font-weight: 600; padding: 11px 28px; }"
        "QTabWidget::pane { background: white; border: 1px solid #d9e2ec; border-radius: 10px; }"
        "QTabBar::tab { background: transparent; border: none; padding: 12px 18px; color: #58718d; }"
        "QTabBar::tab:hover { color: #1769e8; background: #eef5ff; }"
        "QTabBar::tab:selected { color: #1769e8; font-weight: 600; border: none; border-bottom: 2px solid #1769e8; }"
        "QProgressBar { background: #e7edf4; border: none; border-radius: 5px; height: 10px; text-align: center; }"
        "QProgressBar::chunk { background: #2868e8; border-radius: 5px; }"));

    QWidget window;
    window.setWindowTitle(QStringLiteral("Sindre Pack  ·  单文件制作工具"));
    window.resize(980, 520);
    auto *root = new QVBoxLayout(&window);
    root->setContentsMargins(28, 22, 28, 22);
    root->setSpacing(14);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("Sindre Pack"), &window);
    title->setStyleSheet(QStringLiteral("font-size: 17pt; font-weight: 700; color: #2463d4;"));
    header->addWidget(title);
    header->addStretch();
    auto *topCheck = new QCheckBox(QStringLiteral("窗口置顶"), &window);
    auto *tipsCheck = new QCheckBox(QStringLiteral("提示按钮显示作用"), &window);
    auto *registerCheck = new QCheckBox(QStringLiteral("注册右键"), &window);
    header->addWidget(topCheck);
    header->addWidget(tipsCheck);
    header->addWidget(registerCheck);
    auto *advancedButton = new QPushButton(QStringLiteral("高级设置"), &window);
    root->addLayout(header);
    header->addWidget(advancedButton);

    auto *quick = new QGroupBox(QStringLiteral("快速制作"), &window);
    auto *quickLayout = new QVBoxLayout(quick);
    auto *quickActions = new QHBoxLayout;
    auto *importButton = new QPushButton(QStringLiteral("导入设置"), quick);
    auto *exportButton = new QPushButton(QStringLiteral("导出设置"), quick);
    auto *saveButton = new QPushButton(QStringLiteral("保存文件"), quick);
    auto *extractButton = new QPushButton(QStringLiteral("提取 / 修改 / 创建"), quick);
    quickActions->addStretch();
    quickActions->addWidget(importButton);
    quickActions->addWidget(exportButton);
    quickActions->addWidget(saveButton);
    quickActions->addWidget(extractButton);
    quickLayout->addLayout(quickActions);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(12);
    auto *source = pathRow(form, quick, QStringLiteral("源文件夹"), QStringLiteral("选择要打包的文件夹"), true);
    auto *output = pathRow(form, quick, QStringLiteral("保存位置"), QStringLiteral("默认保存到源文件夹旁边"), true);
    auto *entry = pathRow(form, quick, QStringLiteral("入口文件"), QStringLiteral("例如 app.exe"), false);
    auto *flags = new QHBoxLayout;
    auto *executeEntry = new QCheckBox(QStringLiteral("运行入口文件"), quick);
    auto *overwrite = new QCheckBox(QStringLiteral("覆盖现有文件"), quick);
    executeEntry->setChecked(true);
    overwrite->setChecked(true);
    flags->addWidget(executeEntry);
    flags->addWidget(overwrite);
    flags->addStretch();
    form->addRow(QString(), flags);
    quickLayout->addLayout(form);
    quick->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    quick->setMaximumHeight(300);
    root->addWidget(quick);

    auto *tabs = new QTabWidget(&window);
    tabs->setVisible(false);
    QHash<QString, QCheckBox *> optionChecks;
    auto addChecks = [tabs, &optionChecks](const QString &name, const QStringList &items) {
        auto *page = new QWidget(tabs);
        auto *layout = new QGridLayout(page);
        layout->setContentsMargins(22, 20, 22, 20);
        layout->setHorizontalSpacing(40);
        layout->setVerticalSpacing(16);
        for (int i = 0; i < items.size(); ++i) {
            auto *box = check(layout, page, items.at(i), i / 2, i % 2);
            optionChecks.insert(items.at(i), box);
        }
        layout->setRowStretch((items.size() + 1) / 2, 1);
        tabs->addTab(page, name);
    };
    auto *productionPage = new QWidget(tabs);
    auto *productionForm = new QFormLayout(productionPage);
    productionForm->setContentsMargins(22, 20, 22, 20);
    auto *kernel = comboRow(productionForm, productionPage, QStringLiteral("内核"), {QStringLiteral("PECMD"), QStringLiteral("7zSFX")});
    auto *bits = comboRow(productionForm, productionPage, QStringLiteral("程序位数"), {QStringLiteral("64位"), QStringLiteral("32位/64位自适应")});
    auto *method = comboRow(productionForm, productionPage, QStringLiteral("压缩方式"), {QStringLiteral("7z"), QStringLiteral("仅存储")});
    auto *level = comboRow(productionForm, productionPage, QStringLiteral("压缩级别"), {QStringLiteral("极限压缩"), QStringLiteral("标准压缩"), QStringLiteral("极速压缩")});
    auto *compat = comboRow(productionForm, productionPage, QStringLiteral("兼容版本"), {QStringLiteral("默认"), QStringLiteral("XP"), QStringLiteral("Win7"), QStringLiteral("Win10")});
    auto *kernelArgs = textRow(productionForm, productionPage, QStringLiteral("参数"), QStringLiteral("传给内核的参数"));
    Q_UNUSED(bits);
    Q_UNUSED(compat);
    tabs->addTab(productionPage, QStringLiteral("制作参数"));
    addChecks(QStringLiteral("运行方式"), {QStringLiteral("开机运行"), QStringLiteral("隐藏运行"), QStringLiteral("请求管理员"), QStringLiteral("允许多开"), QStringLiteral("不等待"), QStringLiteral("兼容算法"), QStringLiteral("等待所有子进程"), QStringLiteral("运行后打开目录"), QStringLiteral("防修改")});
    addChecks(QStringLiteral("释放策略"), {QStringLiteral("删除释放文件"), QStringLiteral("自我删除"), QStringLiteral("隐藏释放目录"), QStringLiteral("隐藏释放文件"), QStringLiteral("覆盖现有文件"), QStringLiteral("只读文件"), QStringLiteral("解压前删除目标文件夹"), QStringLiteral("创建快捷方式"), QStringLiteral("排除不需要打包的文件")});
    auto *passwordPage = new QWidget(tabs);
    auto *passwordForm = new QFormLayout(passwordPage);
    passwordForm->setContentsMargins(22, 20, 22, 20);
    auto *passwordEnabled = new QCheckBox(QStringLiteral("解压密码"), passwordPage);
    auto *passwordEdit = new QLineEdit(passwordPage);
    passwordEdit->setEchoMode(QLineEdit::Password);
    passwordEdit->setPlaceholderText(QStringLiteral("输入解压密码"));
    passwordForm->addRow(passwordEnabled, passwordEdit);
    auto *autoPassword = new QCheckBox(QStringLiteral("自动输入密码"), passwordPage);
    auto *needPassword = new QCheckBox(QStringLiteral("提取压缩包需要密码"), passwordPage);
    auto *noExtract = new QCheckBox(QStringLiteral("禁止提取文件"), passwordPage);
    auto *useVariable = new QCheckBox(QStringLiteral("使用变量"), passwordPage);
    passwordForm->addRow(autoPassword);
    passwordForm->addRow(needPassword);
    passwordForm->addRow(noExtract);
    passwordForm->addRow(useVariable);
    QObject::connect(passwordEnabled, &QCheckBox::toggled, passwordEdit, &QWidget::setEnabled);
    passwordEdit->setEnabled(false);
    tabs->addTab(passwordPage, QStringLiteral("密码限制"));
    auto *splashPage = new QWidget(tabs);
    auto *splashForm = new QFormLayout(splashPage);
    splashForm->setContentsMargins(22, 20, 22, 20);
    auto *splash = fileFeatureRow(splashForm, splashPage, QStringLiteral("闪屏图片"), QStringLiteral("图片路径"), QStringLiteral("选择图片"));
    auto *seconds = textRow(splashForm, splashPage, QStringLiteral("显示秒数"), QStringLiteral("0"));
    auto *popupUrl = textRow(splashForm, splashPage, QStringLiteral("弹出网址"), QStringLiteral("可选网址"));
    auto *popupText = textRow(splashForm, splashPage, QStringLiteral("弹出文本"), QStringLiteral("可选文本"));
    tabs->addTab(splashPage, QStringLiteral("闪屏弹窗"));
    auto *iconPage = new QWidget(tabs);
    auto *iconForm = new QFormLayout(iconPage);
    iconForm->setContentsMargins(22, 20, 22, 20);
    auto *iconRow = new QWidget(iconPage);
    auto *iconLayout = new QHBoxLayout(iconRow);
    iconLayout->setContentsMargins(0, 0, 0, 0);
    auto *useIcon = new QCheckBox(QStringLiteral("使用图标文件"), iconRow);
    auto *icon = new PathDropEdit(false, iconRow);
    icon->setPlaceholderText(QStringLiteral("选择图标文件"));
    auto *iconImport = new QPushButton(QStringLiteral("文件导入"), iconRow);
    iconLayout->addWidget(useIcon);
    iconLayout->addWidget(icon, 1);
    iconLayout->addWidget(iconImport);
    iconForm->addRow(QString(), iconRow);
    auto *versionRow = new QWidget(iconPage);
    auto *versionLayout = new QHBoxLayout(versionRow);
    versionLayout->setContentsMargins(0, 0, 0, 0);
    auto *useVersion = new QCheckBox(QStringLiteral("写入版本信息"), versionRow);
    auto *version = new PathDropEdit(false, versionRow);
    version->setPlaceholderText(QStringLiteral("选择或编辑版本信息"));
    auto *versionEdit = new QPushButton(QStringLiteral("编辑"), versionRow);
    auto *versionImport = new QPushButton(QStringLiteral("文件导入"), versionRow);
    versionLayout->addWidget(useVersion);
    versionLayout->addWidget(version, 1);
    versionLayout->addWidget(versionEdit);
    versionLayout->addWidget(versionImport);
    iconForm->addRow(QString(), versionRow);
    QObject::connect(iconImport, &QPushButton::clicked, iconPage, [icon, iconPage] {
        const auto value = QFileDialog::getOpenFileName(iconPage, QStringLiteral("选择图标文件"), QString(), QStringLiteral("图标文件 (*.ico);;所有文件 (*.*)"));
        if (!value.isEmpty()) icon->setText(value);
    });
    QObject::connect(versionImport, &QPushButton::clicked, iconPage, [version, iconPage] {
        const auto value = QFileDialog::getOpenFileName(iconPage, QStringLiteral("选择版本信息文件"), QString(), QStringLiteral("资源文件 (*.rc *.res);;所有文件 (*.*)"));
        if (!value.isEmpty()) version->setText(value);
    });
    QObject::connect(versionEdit, &QPushButton::clicked, iconPage, [version, iconPage] {
        bool accepted = false;
        const auto value = QInputDialog::getText(iconPage, QStringLiteral("编辑版本信息"), QStringLiteral("产品版本"), QLineEdit::Normal, version->text(), &accepted);
        if (accepted) version->setText(value);
    });
    QObject::connect(useIcon, &QCheckBox::toggled, icon, &QWidget::setEnabled);
    QObject::connect(useVersion, &QCheckBox::toggled, version, &QWidget::setEnabled);
    useIcon->setChecked(false);
    useVersion->setChecked(false);
    icon->setEnabled(false);
    version->setEnabled(false);
    tabs->addTab(iconPage, QStringLiteral("图标版本"));
    addChecks(QStringLiteral("配置管理"), {QStringLiteral("工具开机运行"), QStringLiteral("保存数据"), QStringLiteral("右键关联时自动制作"), QStringLiteral("版本"), QStringLiteral("完成后退出"), QStringLiteral("完成后打开目录")});
    optionChecks.value(QStringLiteral("允许多开"))->setChecked(true);
    optionChecks.value(QStringLiteral("删除释放文件"))->setChecked(true);
    auto *builderStartup = optionChecks.value(QStringLiteral("工具开机运行"));
    QSettings uiSettings(QStringLiteral("SindreYang"), QStringLiteral("SindrePackApp"));
    const bool restoreData = uiSettings.value(QStringLiteral("saveData"), false).toBool();
    if (restoreData) {
        source->setText(uiSettings.value(QStringLiteral("source")).toString());
        output->setText(uiSettings.value(QStringLiteral("output")).toString());
        entry->setText(uiSettings.value(QStringLiteral("entry")).toString());
        kernel->setCurrentText(uiSettings.value(QStringLiteral("kernel"), QStringLiteral("PECMD")).toString());
        method->setCurrentText(uiSettings.value(QStringLiteral("method"), QStringLiteral("7z")).toString());
        level->setCurrentText(uiSettings.value(QStringLiteral("level"), QStringLiteral("极限压缩")).toString());
        kernelArgs->setText(uiSettings.value(QStringLiteral("kernelArgs")).toString());
        executeEntry->setChecked(uiSettings.value(QStringLiteral("executeEntry"), true).toBool());
        overwrite->setChecked(uiSettings.value(QStringLiteral("overwrite"), true).toBool());
        topCheck->setChecked(uiSettings.value(QStringLiteral("topMost"), false).toBool());
        registerCheck->setChecked(uiSettings.value(QStringLiteral("registerShell"), false).toBool());
    }
    const auto savedOptions = uiSettings.value(QStringLiteral("options")).toStringList();
    for (auto it = optionChecks.cbegin(); it != optionChecks.cend(); ++it)
        it.value()->setChecked(savedOptions.contains(it.key()));
    optionChecks.value(QStringLiteral("允许多开"))->setChecked(uiSettings.value(QStringLiteral("allowMultiple"), true).toBool());
    optionChecks.value(QStringLiteral("删除释放文件"))->setChecked(uiSettings.value(QStringLiteral("deleteRelease"), true).toBool());
    QObject::connect(&app, &QApplication::aboutToQuit, &window, [&] {
        const bool saveData = optionChecks.value(QStringLiteral("保存数据"))->isChecked();
        uiSettings.setValue(QStringLiteral("saveData"), saveData);
        if (!saveData) return;
        uiSettings.setValue(QStringLiteral("source"), source->text());
        uiSettings.setValue(QStringLiteral("output"), output->text());
        uiSettings.setValue(QStringLiteral("entry"), entry->text());
        uiSettings.setValue(QStringLiteral("kernel"), kernel->currentText());
        uiSettings.setValue(QStringLiteral("method"), method->currentText());
        uiSettings.setValue(QStringLiteral("level"), level->currentText());
        uiSettings.setValue(QStringLiteral("kernelArgs"), kernelArgs->text());
        uiSettings.setValue(QStringLiteral("executeEntry"), executeEntry->isChecked());
        uiSettings.setValue(QStringLiteral("overwrite"), overwrite->isChecked());
        uiSettings.setValue(QStringLiteral("topMost"), topCheck->isChecked());
        uiSettings.setValue(QStringLiteral("registerShell"), registerCheck->isChecked());
        QStringList enabledOptions;
        for (auto it = optionChecks.cbegin(); it != optionChecks.cend(); ++it)
            if (it.value()->isChecked()) enabledOptions.append(it.key());
        uiSettings.setValue(QStringLiteral("options"), enabledOptions);
        uiSettings.setValue(QStringLiteral("allowMultiple"), optionChecks.value(QStringLiteral("允许多开"))->isChecked());
        uiSettings.setValue(QStringLiteral("deleteRelease"), optionChecks.value(QStringLiteral("删除释放文件"))->isChecked());
    });
    QObject::connect(topCheck, &QCheckBox::toggled, &window, [&window](bool enabled) {
        window.setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
        window.show();
    });
    QObject::connect(registerCheck, &QCheckBox::toggled, &window, [](bool enabled) {
        setShellRegistration(enabled);
    });
    QObject::connect(builderStartup, &QCheckBox::toggled, &window, [](bool enabled) {
        QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
        const auto key = QStringLiteral("SindrePackApp");
        if (enabled) settings.setValue(key, QCoreApplication::applicationFilePath().replace('/', '\\'));
        else settings.remove(key);
    });
    if (topCheck->isChecked()) {
        window.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        window.show();
    }
    if (registerCheck->isChecked()) setShellRegistration(true);
    {
        QSettings startupSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
        builderStartup->setChecked(startupSettings.contains(QStringLiteral("SindrePackApp")));
    }
    tipsCheck->setToolTip(QStringLiteral("显示控件的功能提示"));
    registerCheck->setToolTip(QStringLiteral("将 Sindre Pack 注册到资源管理器右键菜单"));
    const auto startupArguments = QCoreApplication::arguments();
    if (startupArguments.size() > 1) {
        const auto selected = std::filesystem::path(startupArguments.at(1).toStdWString());
        std::error_code selectedError;
        if (std::filesystem::is_directory(selected, selectedError)) source->setText(QString::fromStdWString(selected.wstring()));
        else if (std::filesystem::is_regular_file(selected, selectedError)) entry->setText(QString::fromStdWString(selected.wstring()));
    }
    root->addWidget(tabs, 1);

    QObject::connect(advancedButton, &QPushButton::clicked, &window, [tabs, advancedButton] {
        const bool visible = !tabs->isVisible();
        tabs->setVisible(visible);
        advancedButton->setText(visible ? QStringLiteral("收起高级设置") : QStringLiteral("高级设置"));
        auto *window = advancedButton->window();
        window->resize(window->width(), visible ? 760 : 520);
    });

    auto *progress = new QProgressBar(&window);
    progress->setRange(0, 100);
    progress->setValue(0);
    root->addWidget(progress);

    auto *actions = new QHBoxLayout;
    auto *buildButton = new QPushButton(QStringLiteral("制作单文件"), &window);
    buildButton->setObjectName(QStringLiteral("primary"));
    actions->addStretch(1);
    actions->addWidget(buildButton);
    actions->addStretch(1);
    root->addLayout(actions);

    QObject::connect(saveButton, &QPushButton::clicked, &window, [&] {
        const auto value = QFileDialog::getSaveFileName(&window, QStringLiteral("保存输出文件"),
                                                        QStringLiteral("单文件.exe"), QStringLiteral("可执行文件 (*.exe)"));
        if (!value.isEmpty()) output->setText(value);
    });
    QObject::connect(exportButton, &QPushButton::clicked, &window, [&] {
        const auto value = QFileDialog::getSaveFileName(&window, QStringLiteral("导出设置"),
                                                        QStringLiteral("sindre-pack-settings.json"), QStringLiteral("JSON 文件 (*.json)"));
        if (value.isEmpty()) return;
        QJsonObject object{{QStringLiteral("source"), source->text()}, {QStringLiteral("output"), output->text()},
                           {QStringLiteral("entry"), entry->text()}, {QStringLiteral("executeEntry"), executeEntry->isChecked()},
                           {QStringLiteral("overwrite"), overwrite->isChecked()}, {QStringLiteral("kernel"), kernel->currentText()},
                           {QStringLiteral("method"), method->currentText()}, {QStringLiteral("level"), level->currentText()},
                           {QStringLiteral("kernelArgs"), kernelArgs->text()}, {QStringLiteral("topMost"), topCheck->isChecked()},
                           {QStringLiteral("registerShell"), registerCheck->isChecked()}, {QStringLiteral("splashPath"), splash->text()},
                           {QStringLiteral("splashSeconds"), seconds->text()}, {QStringLiteral("popupUrl"), popupUrl->text()},
                           {QStringLiteral("popupText"), popupText->text()}, {QStringLiteral("passwordEnabled"), passwordEnabled->isChecked()},
                           {QStringLiteral("password"), passwordEdit->text()}, {QStringLiteral("iconEnabled"), useIcon->isChecked()},
                           {QStringLiteral("iconPath"), icon->text()}, {QStringLiteral("versionEnabled"), useVersion->isChecked()},
                           {QStringLiteral("version"), version->text()}};
        QJsonArray enabledOptions;
        for (auto it = optionChecks.cbegin(); it != optionChecks.cend(); ++it)
            if (it.value()->isChecked()) enabledOptions.append(it.key());
        object.insert(QStringLiteral("options"), enabledOptions);
        QFile file(value);
        if (file.open(QIODevice::WriteOnly)) file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    });
    QObject::connect(importButton, &QPushButton::clicked, &window, [&] {
        const auto value = QFileDialog::getOpenFileName(&window, QStringLiteral("导入设置"), QString(), QStringLiteral("JSON 文件 (*.json)"));
        if (value.isEmpty()) return;
        QFile file(value);
        if (!file.open(QIODevice::ReadOnly)) return;
        const auto object = QJsonDocument::fromJson(file.readAll()).object();
        source->setText(object.value(QStringLiteral("source")).toString());
        output->setText(object.value(QStringLiteral("output")).toString());
        entry->setText(object.value(QStringLiteral("entry")).toString());
        executeEntry->setChecked(object.value(QStringLiteral("executeEntry")).toBool(true));
        overwrite->setChecked(object.value(QStringLiteral("overwrite")).toBool(true));
        kernel->setCurrentText(object.value(QStringLiteral("kernel")).toString(kernel->currentText()));
        method->setCurrentText(object.value(QStringLiteral("method")).toString(method->currentText()));
        level->setCurrentText(object.value(QStringLiteral("level")).toString(level->currentText()));
        kernelArgs->setText(object.value(QStringLiteral("kernelArgs")).toString());
        topCheck->setChecked(object.value(QStringLiteral("topMost")).toBool(topCheck->isChecked()));
        registerCheck->setChecked(object.value(QStringLiteral("registerShell")).toBool(registerCheck->isChecked()));
        splash->setText(object.value(QStringLiteral("splashPath")).toString());
        seconds->setText(object.value(QStringLiteral("splashSeconds")).toString(seconds->text()));
        popupUrl->setText(object.value(QStringLiteral("popupUrl")).toString());
        popupText->setText(object.value(QStringLiteral("popupText")).toString());
        passwordEnabled->setChecked(object.value(QStringLiteral("passwordEnabled")).toBool(false));
        passwordEdit->setText(object.value(QStringLiteral("password")).toString());
        useIcon->setChecked(object.value(QStringLiteral("iconEnabled")).toBool(false));
        icon->setText(object.value(QStringLiteral("iconPath")).toString());
        useVersion->setChecked(object.value(QStringLiteral("versionEnabled")).toBool(false));
        version->setText(object.value(QStringLiteral("version")).toString());
        const auto importedOptions = object.value(QStringLiteral("options")).toArray();
        for (auto it = optionChecks.cbegin(); it != optionChecks.cend(); ++it) {
            bool enabledOption = false;
            for (const auto &option : importedOptions)
                if (option.toString() == it.key()) { enabledOption = true; break; }
            it.value()->setChecked(enabledOption);
        }
    });
    QObject::connect(extractButton, &QPushButton::clicked, &window, [&] {
        showManageDialog(&window);
    });

    QObject::connect(buildButton, &QPushButton::clicked, &window, [&] {
        if (source->text().isEmpty() || entry->text().isEmpty()) {
            QMessageBox::warning(&window, QStringLiteral("参数不完整"), QStringLiteral("请先选择源文件夹并填写入口文件。"));
            return;
        }
        PackRequest request;
        request.source_dir = source->text().toStdWString();
        auto entryPath = std::filesystem::path(entry->text().toStdWString());
        if (entryPath.is_absolute()) {
            std::error_code relativeError;
            entryPath = std::filesystem::relative(entryPath, request.source_dir, relativeError);
            if (relativeError) entryPath = entryPath.filename();
        }
        request.entry_point = entryPath.lexically_normal();
        auto outputPath = std::filesystem::path(output->text().toStdWString());
        if (outputPath.empty()) {
            const auto sourcePath = std::filesystem::path(source->text().toStdWString());
            outputPath = sourcePath.parent_path() / (sourcePath.filename().wstring() + L"_single.exe");
        }
        else if (outputPath.extension().empty()) outputPath /= L"single_file.exe";
        request.output_exe = outputPath;
        request.execute_entry = executeEntry->isChecked();
        request.overwrite = overwrite->isChecked();
        request.kernel = kernel->currentText().toStdWString();
        request.compression = method->currentText() == QStringLiteral("7z") ? L"7z" : L"store";
        request.compression_level = level->currentText().toStdWString();
        request.packer = L"不加壳";
        auto enabled = [&optionChecks](const QString &name, bool fallback = false) {
            return optionChecks.contains(name) ? optionChecks.value(name)->isChecked() : fallback;
        };
        request.run_at_startup = enabled(QStringLiteral("开机运行"));
        request.hidden_run = enabled(QStringLiteral("隐藏运行"));
        request.request_admin = enabled(QStringLiteral("请求管理员"));
        request.allow_multiple = enabled(QStringLiteral("允许多开"), true);
        request.no_wait = enabled(QStringLiteral("不等待"));
        request.open_release_dir = enabled(QStringLiteral("运行后打开目录"));
        request.delete_release = enabled(QStringLiteral("删除释放文件"), true);
        request.self_delete = enabled(QStringLiteral("自我删除"));
        request.hide_release_dir = enabled(QStringLiteral("隐藏释放目录"));
        request.hide_release_files = enabled(QStringLiteral("隐藏释放文件"));
        request.read_only = enabled(QStringLiteral("只读文件"));
        request.create_shortcut = enabled(QStringLiteral("创建快捷方式"));
        request.protect_modification = enabled(QStringLiteral("防修改"));
        request.prohibit_extract = noExtract->isChecked();
        request.splash_path = splash->text().toStdWString();
        bool splashSecondsOk = false;
        request.splash_seconds = seconds->text().toInt(&splashSecondsOk);
        if (!splashSecondsOk) request.splash_seconds = 0;
        request.popup_url = popupUrl->text().toStdWString();
        request.popup_text = popupText->text().toStdWString();
        if (passwordEnabled->isChecked()) request.archive_password = passwordEdit->text().toStdWString();
        else {
            const auto args = kernelArgs->text().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            for (const auto &arg : args) request.forwarded_args.push_back(arg.toStdWString());
        }
        if (useIcon->isChecked()) request.icon_path = icon->text().toStdWString();
        if (useVersion->isChecked()) request.product_version = version->text().toStdWString();
        auto backend = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx);
        std::wstring validationError;
        if (!backend->validate(request, validationError)) {
            progress->setValue(0);
            QMessageBox::critical(&window, QStringLiteral("制作失败"), QString::fromStdWString(validationError));
            return;
        }
        const bool openAfterBuild = enabled(QStringLiteral("完成后打开目录"));
        const bool exitAfterBuild = enabled(QStringLiteral("完成后退出"));
        const auto outputDirectory = outputPath.parent_path();
        progress->setValue(20);
        buildButton->setEnabled(false);
        auto *watcher = new QFutureWatcher<sindre::pack::PackResult>(&window);
        QObject::connect(watcher, &QFutureWatcher<sindre::pack::PackResult>::finished, &window,
                         [&, watcher, openAfterBuild, exitAfterBuild, outputDirectory] {
            const auto result = watcher->result();
            progress->setValue(result.ok ? 100 : 0);
            buildButton->setEnabled(true);
            if (!result.ok) {
                QMessageBox::critical(&window, QStringLiteral("制作失败"), QString::fromStdWString(result.error));
            } else {
                QMessageBox::information(&window, QStringLiteral("制作完成"), QStringLiteral("单文件已生成。"));
                if (openAfterBuild)
                    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(outputDirectory.wstring())));
                if (exitAfterBuild)
                    QTimer::singleShot(0, &app, &QApplication::quit);
            }
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([request] {
            return sindre::pack::make_backend(sindre::pack::BackendKind::Sfx)->pack(request);
        }));
    });

    window.show();
    return app.exec();
}


