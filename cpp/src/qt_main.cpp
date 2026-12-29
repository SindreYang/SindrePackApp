#include "pack_core.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QWidget>

using sindre::pack::PackRequest;

static QLineEdit *pathRow(QFormLayout *form, QWidget *parent, const QString &label,
                          const QString &placeholder, bool directory) {
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *edit = new QLineEdit(row);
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
    auto *edit = new QLineEdit(row);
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

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setStyle(QStringLiteral("Fusion"));
    app.setApplicationName(QStringLiteral("Sindre PackApp"));
    app.setStyleSheet(QStringLiteral(
        "QWidget { font-family: 'Microsoft YaHei'; font-size: 10pt; color: #17324d; }"
        "QLabel, QCheckBox { background: transparent; }"
        "QMainWindow, QWidget { background: #f5f7fa; }"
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
    window.resize(980, 760);
    auto *root = new QVBoxLayout(&window);
    root->setContentsMargins(28, 22, 28, 22);
    root->setSpacing(14);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("Sindre Pack"), &window);
    title->setStyleSheet(QStringLiteral("font-size: 17pt; font-weight: 700; color: #2463d4;"));
    header->addWidget(title);
    header->addStretch();
    header->addWidget(new QCheckBox(QStringLiteral("窗口置顶"), &window));
    header->addWidget(new QCheckBox(QStringLiteral("提示按钮显示作用"), &window));
    header->addWidget(new QCheckBox(QStringLiteral("注册右键"), &window));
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
    Q_UNUSED(kernel); Q_UNUSED(bits); Q_UNUSED(method); Q_UNUSED(level); Q_UNUSED(compat); Q_UNUSED(kernelArgs);
    tabs->addTab(productionPage, QStringLiteral("制作参数"));
    addChecks(QStringLiteral("运行方式"), {QStringLiteral("开机运行"), QStringLiteral("隐藏运行"), QStringLiteral("请求管理员"), QStringLiteral("允许多开"), QStringLiteral("不等待"), QStringLiteral("兼容算法"), QStringLiteral("等待所有子进程"), QStringLiteral("运行后打开目录")});
    addChecks(QStringLiteral("释放策略"), {QStringLiteral("删除释放文件"), QStringLiteral("自我删除"), QStringLiteral("隐藏释放目录"), QStringLiteral("隐藏释放文件"), QStringLiteral("覆盖现有文件"), QStringLiteral("只读文件"), QStringLiteral("解压前删除目标文件夹"), QStringLiteral("创建快捷方式"), QStringLiteral("排除不需要打包的文件")});
    addChecks(QStringLiteral("密码限制"), {QStringLiteral("解压密码"), QStringLiteral("自动输入密码"), QStringLiteral("提取压缩包需要密码"), QStringLiteral("禁止提取文件"), QStringLiteral("使用变量")});
    auto *splashPage = new QWidget(tabs);
    auto *splashForm = new QFormLayout(splashPage);
    splashForm->setContentsMargins(22, 20, 22, 20);
    auto *splash = fileFeatureRow(splashForm, splashPage, QStringLiteral("闪屏图片"), QStringLiteral("图片路径"), QStringLiteral("选择图片"));
    auto *seconds = textRow(splashForm, splashPage, QStringLiteral("显示秒数"), QStringLiteral("0"));
    auto *popupUrl = textRow(splashForm, splashPage, QStringLiteral("弹出网址"), QStringLiteral("可选网址"));
    auto *popupText = textRow(splashForm, splashPage, QStringLiteral("弹出文本"), QStringLiteral("可选文本"));
    Q_UNUSED(seconds);
    tabs->addTab(splashPage, QStringLiteral("闪屏弹窗"));
    auto *iconPage = new QWidget(tabs);
    auto *iconForm = new QFormLayout(iconPage);
    iconForm->setContentsMargins(22, 20, 22, 20);
    auto *icon = fileFeatureRow(iconForm, iconPage, QStringLiteral("图标文件"), QStringLiteral("选择图标文件"), QStringLiteral("文件导入"));
    auto *version = fileFeatureRow(iconForm, iconPage, QStringLiteral("版本文件"), QStringLiteral("选择或编辑版本信息"), QStringLiteral("文件导入"));
    Q_UNUSED(icon); Q_UNUSED(version);
    tabs->addTab(iconPage, QStringLiteral("图标版本"));
    addChecks(QStringLiteral("配置管理"), {QStringLiteral("工具开机运行"), QStringLiteral("保存数据"), QStringLiteral("右键关联时自动制作"), QStringLiteral("版本"), QStringLiteral("完成后退出"), QStringLiteral("完成后打开目录")});
    optionChecks.value(QStringLiteral("允许多开"))->setChecked(true);
    optionChecks.value(QStringLiteral("删除释放文件"))->setChecked(true);
    root->addWidget(tabs, 1);

    QObject::connect(advancedButton, &QPushButton::clicked, &window, [tabs, advancedButton] {
        const bool visible = !tabs->isVisible();
        tabs->setVisible(visible);
        advancedButton->setText(visible ? QStringLiteral("收起高级设置") : QStringLiteral("高级设置"));
    });

    auto *actions = new QHBoxLayout;
    auto *buildButton = new QPushButton(QStringLiteral("制作单文件"), &window);
    buildButton->setObjectName(QStringLiteral("primary"));
    actions->addStretch(1);
    actions->addWidget(buildButton);
    actions->addStretch(1);
    root->addLayout(actions);
    auto *progress = new QProgressBar(&window);
    progress->setRange(0, 100);
    progress->setValue(0);
    root->addWidget(progress);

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
                           {QStringLiteral("overwrite"), overwrite->isChecked()}};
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
    });

    QObject::connect(buildButton, &QPushButton::clicked, &window, [&] {
        if (source->text().isEmpty() || entry->text().isEmpty()) {
            QMessageBox::warning(&window, QStringLiteral("参数不完整"), QStringLiteral("请先选择源文件夹并填写入口文件。"));
            return;
        }
        PackRequest request;
        request.source_dir = source->text().toStdWString();
        request.entry_point = entry->text().toStdWString();
        auto outputPath = std::filesystem::path(output->text().toStdWString());
        if (outputPath.empty()) outputPath = std::filesystem::path(source->text().toStdWString()) / L"single_file.exe";
        else if (outputPath.extension().empty()) outputPath /= L"single_file.exe";
        request.output_exe = outputPath;
        request.execute_entry = executeEntry->isChecked();
        request.overwrite = overwrite->isChecked();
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
        request.splash_path = splash->text().toStdWString();
        request.popup_url = popupUrl->text().toStdWString();
        request.popup_text = popupText->text().toStdWString();
        progress->setValue(20);
        auto result = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx)->pack(request);
        progress->setValue(result.ok ? 100 : 0);
        if (!result.ok) QMessageBox::critical(&window, QStringLiteral("制作失败"), QString::fromStdWString(result.error));
        else QMessageBox::information(&window, QStringLiteral("制作完成"), QStringLiteral("单文件已生成。"));
    });

    window.show();
    return app.exec();
}
