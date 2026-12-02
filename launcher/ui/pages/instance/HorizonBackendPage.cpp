// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBackendPage.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "DesktopServices.h"
#include "horizon/HorizonCliTask.h"
#include "horizon/HorizonInstance.h"
#include "horizon/HorizonRuntimeInstallTask.h"
#include "ui/dialogs/ProgressDialog.h"

HorizonBackendPage::HorizonBackendPage(HorizonInstance* inst, QWidget* parent) : QWidget(parent), m_inst(inst)
{
    auto* mainLayout = new QVBoxLayout(this);
    auto* formLayout = new QFormLayout;
    mainLayout->addLayout(formLayout);

    m_backendValue = new QLabel(this);
    m_homeValue = new QLabel(this);
    m_launcherHomeValue = new QLabel(this);
    for (auto* label : { m_backendValue, m_homeValue, m_launcherHomeValue }) {
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(true);
    }

    formLayout->addRow(tr("Backend"), m_backendValue);
    formLayout->addRow(tr("HORIZON_HOME"), m_homeValue);
    formLayout->addRow(tr("HORIZON_LAUNCHER_HOME"), m_launcherHomeValue);

    auto* refreshButton = new QPushButton(tr("Refresh"), this);
    formLayout->addRow(refreshButton);

    auto* buttonLayout = new QGridLayout;
    mainLayout->addLayout(buttonLayout);

    auto* offlineButton = new QPushButton(tr("Install from offline archive…"), this);
    auto* onlineButton = new QPushButton(tr("Install version (online)…"), this);
    auto* prepareButton = new QPushButton(tr("Prepare"), this);
    auto* signInButton = new QPushButton(tr("Sign in…"), this);
    auto* buildButton = new QPushButton(tr("Build native mods…"), this);
    auto* openButton = new QPushButton(tr("Open instance folder"), this);

    buttonLayout->addWidget(offlineButton, 0, 0);
    buttonLayout->addWidget(onlineButton, 0, 1);
    buttonLayout->addWidget(prepareButton, 0, 2);
    buttonLayout->addWidget(signInButton, 1, 0);
    buttonLayout->addWidget(buildButton, 1, 1);
    buttonLayout->addWidget(openButton, 1, 2);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setPlaceholderText(tr("Backend task output will appear here."));
    m_log->setMinimumHeight(140);
    mainLayout->addWidget(m_log, 1);

    m_buttons = { refreshButton, offlineButton, onlineButton, prepareButton, signInButton, buildButton, openButton };

    connect(refreshButton, &QPushButton::clicked, this, &HorizonBackendPage::refresh);
    connect(offlineButton, &QPushButton::clicked, this, &HorizonBackendPage::installOfflineArchive);
    connect(onlineButton, &QPushButton::clicked, this, &HorizonBackendPage::installOnlineVersion);
    connect(prepareButton, &QPushButton::clicked, this, &HorizonBackendPage::prepare);
    connect(signInButton, &QPushButton::clicked, this, &HorizonBackendPage::signIn);
    connect(buildButton, &QPushButton::clicked, this, &HorizonBackendPage::buildNativeMods);
    connect(openButton, &QPushButton::clicked, this, &HorizonBackendPage::openInstanceFolder);

    refresh();
}

void HorizonBackendPage::openedImpl()
{
    refresh();
}

void HorizonBackendPage::refresh()
{
    const QString backend = m_inst->backendExecutable();
    m_backendValue->setText(backend.isEmpty() ? tr("not found") : backend);
    m_homeValue->setText(m_inst->gameRoot());
    m_launcherHomeValue->setText(m_inst->backendRoot());
}

void HorizonBackendPage::installOfflineArchive()
{
    if (m_task) {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(this, tr("Select Horizon offline archive"), m_inst->gameRoot(),
                                                       tr("Horizon offline archive (*.tar.gz)"));
    if (path.isEmpty()) {
        return;
    }

    bool accepted = false;
    const QString expectedSha256 =
        QInputDialog::getText(this, tr("Expected SHA-256"), tr("Expected SHA-256 (leave empty to skip verification):"),
                              QLineEdit::Normal, QString(), &accepted)
            .trimmed();
    if (!accepted) {
        return;
    }

    static const QRegularExpression sha256Pattern(QStringLiteral("^[0-9a-fA-F]{64}$"));
    if (!expectedSha256.isEmpty() && !sha256Pattern.match(expectedSha256).hasMatch()) {
        QMessageBox::critical(this, tr("Invalid SHA-256"),
                              tr("The expected SHA-256 must contain exactly 64 hexadecimal characters, or be empty to skip verification."));
        return;
    }

    auto task = makeShared<HorizonRuntimeInstallTask>(path, m_inst->backendRoot());
    task->setExpectedSha256(expectedSha256);
    runTask(task);
}

void HorizonBackendPage::installOnlineVersion()
{
    if (m_task || !ensureBackend()) {
        return;
    }

    bool accepted = false;
    const QString version = QInputDialog::getText(this, tr("Install Horizon version"), tr("Version:"), QLineEdit::Normal,
                                                   QStringLiteral("latest"), &accepted)
                                .trimmed();
    if (!accepted || version.isEmpty()) {
        return;
    }

    runCli({ QStringLiteral("install"), version }, tr("Installing Horizon"));
}

void HorizonBackendPage::prepare()
{
    runCli({ QStringLiteral("prepare") }, tr("Preparing Horizon"));
}

void HorizonBackendPage::signIn()
{
    runCli({ QStringLiteral("account"), QStringLiteral("sign-in") }, tr("Signing in to Horizon"));
}

void HorizonBackendPage::buildNativeMods()
{
    if (m_task || !ensureBackend()) {
        return;
    }

    const auto answer = QMessageBox::warning(
        this, tr("Build native mods?"),
        tr("Native mods are compiled into machine code and run without a sandbox. Continue only for mods you trust.\n\n"
           "The SDK is downloaded from the mirror configured by HorizonSdkMirror.\n\n"
           "Build native mods?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    runCli({ QStringLiteral("native-build"), QStringLiteral("--trust-native-code") }, tr("Building Horizon native mods"), true);
}

void HorizonBackendPage::openInstanceFolder()
{
    DesktopServices::openPath(m_inst->gameRoot(), true);
}

bool HorizonBackendPage::ensureBackend()
{
    if (!m_inst->backendExecutable().isEmpty()) {
        return true;
    }

    QMessageBox::warning(this, tr("Horizon backend not found"), tr("Install the Horizon backend first."));
    return false;
}

void HorizonBackendPage::runCli(const QStringList& arguments, const QString& description, bool nativeBuild)
{
    if (m_task || !ensureBackend()) {
        return;
    }

    auto task = makeShared<HorizonCliTask>(m_inst->backendExecutable(), arguments, m_inst->backendEnvironment(nativeBuild),
                                           m_inst->gameRoot(), description);
    runTask(task);
}

void HorizonBackendPage::runTask(Task::Ptr task)
{
    if (m_task || !task) {
        return;
    }

    m_task = task;
    updateActions();

    connect(task.get(), &Task::warningLogged, this, [this](const QString& warning) { appendLog(warning); });
    connect(task.get(), &Task::status, this, [this](const QString& status) { appendLog(status); });
    connect(task.get(), &Task::details, this, [this](const QString& details) { appendLog(details); });

    ProgressDialog dialog(this);
    dialog.execWithTask(m_task.get());

    const auto state = task->getState();
    QString failure = task->failReason();
    if (failure.isEmpty()) {
        failure = tr("Unknown error.");
    }

    m_task.reset();
    updateActions();
    refresh();

    if (task->wasSuccessful()) {
        appendLog(tr("Task completed successfully."));
    } else if (state == Task::State::AbortedByUser) {
        appendLog(tr("Task cancelled."));
    } else {
        appendLog(tr("Task failed: %1").arg(failure));
        QMessageBox::critical(this, tr("Horizon backend task failed"), failure);
    }
}

void HorizonBackendPage::appendLog(const QString& line)
{
    m_log->appendPlainText(line);
}

void HorizonBackendPage::updateActions()
{
    const bool busy = static_cast<bool>(m_task);
    for (auto* button : m_buttons) {
        button->setEnabled(!busy);
    }
}
