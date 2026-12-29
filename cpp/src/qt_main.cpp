#include "pack_core.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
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
    title->setStyleSheet(QStringLiteral("font-size: 19pt; font-weight: 700; color: #2463d4;"));
    header->addWidget(title);
    header->addStretch();
    header->addWidget(new QCheckBox(QStringLiteral("窗口置顶"), &window));
    header->addWidget(new QCheckBox(QStringLiteral("提示按钮显示作用"), &window));
    header->addWidget(new QCheckBox(QStringLiteral("注册右键"), &window));
    root->addLayout(header);

    auto *quick = new QGroupBox(QStringLiteral("快速制作"), &window);
    auto *form = new QFormLayout(quick);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(12);
    auto *source = pathRow(form, quick, QStringLiteral("源文件夹"), QStringLiteral("选择要打包的文件夹"), true);
    auto *output = pathRow(form, quick, QStringLiteral("保存位置"), QStringLiteral("默认保存到源文件夹旁边"), true);
    auto *entry = pathRow(form, quick, QStringLiteral("入口文件"), QStringLiteral("例如 app.exe"), false);
    auto *flags = new QHBoxLayout;
    flags->addWidget(new QCheckBox(QStringLiteral("运行入口文件"), quick));
    flags->addWidget(new QCheckBox(QStringLiteral("覆盖现有文件"), quick));
    flags->addStretch();
    form->addRow(QString(), flags);
    root->addWidget(quick);

    auto *tabs = new QTabWidget(&window);
    auto addChecks = [tabs](const QString &name, const QStringList &items) {
        auto *page = new QWidget(tabs);
        auto *layout = new QFormLayout(page);
        for (const auto &item : items) layout->addRow(new QCheckBox(item, page));
        tabs->addTab(page, name);
    };
    addChecks(QStringLiteral("制作参数"), {QStringLiteral("兼容算法"), QStringLiteral("覆盖现有文件"), QStringLiteral("压缩级别")});
    addChecks(QStringLiteral("运行方式"), {QStringLiteral("开机运行"), QStringLiteral("隐藏运行"), QStringLiteral("请求管理员"), QStringLiteral("允许多开"), QStringLiteral("防修改")});
    addChecks(QStringLiteral("释放策略"), {QStringLiteral("删除释放文件"), QStringLiteral("隐藏释放目录"), QStringLiteral("只读文件"), QStringLiteral("解压前删除目标文件夹"), QStringLiteral("运行后打开目录")});
    addChecks(QStringLiteral("密码限制"), {QStringLiteral("解压密码"), QStringLiteral("自动输入密码"), QStringLiteral("提取压缩包需要密码"), QStringLiteral("禁止提取文件"), QStringLiteral("使用变量")});
    addChecks(QStringLiteral("闪屏弹窗"), {QStringLiteral("闪屏图片"), QStringLiteral("弹出网址"), QStringLiteral("弹出文本")});
    addChecks(QStringLiteral("图标版本"), {QStringLiteral("使用图标文件"), QStringLiteral("写入版本信息")});
    addChecks(QStringLiteral("配置管理"), {QStringLiteral("保存数据"), QStringLiteral("右键关联时自动制作"), QStringLiteral("完成后退出"), QStringLiteral("完成后打开目录")});
    root->addWidget(tabs, 1);

    auto *actions = new QHBoxLayout;
    auto *importButton = new QPushButton(QStringLiteral("导入设置"), &window);
    auto *exportButton = new QPushButton(QStringLiteral("导出设置"), &window);
    auto *extractButton = new QPushButton(QStringLiteral("提取 / 修改 / 创建"), &window);
    auto *buildButton = new QPushButton(QStringLiteral("制作单文件"), &window);
    buildButton->setObjectName(QStringLiteral("primary"));
    actions->addWidget(importButton);
    actions->addWidget(exportButton);
    actions->addWidget(extractButton);
    actions->addStretch();
    actions->addWidget(buildButton);
    root->addLayout(actions);
    auto *progress = new QProgressBar(&window);
    progress->setRange(0, 100);
    progress->setValue(0);
    root->addWidget(progress);

    QObject::connect(buildButton, &QPushButton::clicked, &window, [&] {
        if (source->text().isEmpty() || entry->text().isEmpty()) {
            QMessageBox::warning(&window, QStringLiteral("参数不完整"), QStringLiteral("请先选择源文件夹并填写入口文件。"));
            return;
        }
        PackRequest request;
        request.source_dir = source->text().toStdWString();
        request.entry_point = entry->text().toStdWString();
        request.output_exe = (output->text().isEmpty() ? source->text() + QStringLiteral("_single.exe") : output->text()).toStdWString();
        request.execute_entry = true;
        request.overwrite = true;
        progress->setValue(20);
        auto result = sindre::pack::make_backend(sindre::pack::BackendKind::Sfx)->pack(request);
        progress->setValue(result.ok ? 100 : 0);
        if (!result.ok) QMessageBox::critical(&window, QStringLiteral("制作失败"), QString::fromStdWString(result.error));
        else QMessageBox::information(&window, QStringLiteral("制作完成"), QStringLiteral("单文件已生成。"));
    });

    window.show();
    return app.exec();
}
