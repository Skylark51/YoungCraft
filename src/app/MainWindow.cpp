#include "app/MainWindow.h"

#include "analysis/AnalysisEngine.h"
#include "app/ParseWorker.h"
#include "animation/AnimationController.h"
#include "export/ImageExporter.h"
#include "render/MoleculeView.h"
#include "ui/AnalysisPanel.h"
#include "ui/StyleEditorDialog.h"

#include <QActionGroup>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QIcon>
#include <QCloseEvent>
#include <QCursor>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenuBar>
#include <QPushButton>
#include <QProcess>
#include <QSettings>
#include <QScreen>
#include <QWindow>
#include <QTimer>
#include <QLayout>
#include <QToolButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextEdit>
#include <QThread>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <functional>
#include <QListWidget>
#include <QShortcut>
#include <QStackedWidget>
#include <QPointer>

namespace youngcraft {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setObjectName(QStringLiteral("YoungcraftMainWindow"));
    setWindowIcon(QIcon(QStringLiteral(":/youngcraft/icon.png")));
    m_style = StyleManager::load();
    // C-bound hydrogens are hidden per atom on file load, matching the toolbar.
    // Keep other H visible and allow the reset action to restore C-H.
    m_style.showHydrogen = true;
    createUi();
    setAcceptDrops(true);
    createMenus();
    createToolBar();
    qApp->installEventFilter(this);
    const QSettings settings;
    auto screenKey = [](QScreen *s) {
        return QStringLiteral("window/size/") + (s->manufacturer()+s->model()+s->serialNumber()+s->name()).toUtf8().toHex();
    };
    auto *target = QGuiApplication::screenAt(QCursor::pos());
    if (!target) target = screen();
    const bool restored = restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    if (!restored || settings.contains(screenKey(target))) {
        const QRect area = target->availableGeometry();
        resize(settings.value(screenKey(target), QSize(1400, 900)).toSize().boundedTo(area.size()));
        move(area.topLeft() + QPoint((area.width()-width())/2, (area.height()-height())/2));
    }
    restoreState(settings.value(QStringLiteral("window/sidebarPanelState")).toByteArray());
    if (!settings.contains("window/sidebarPanelState")) m_explorerDock->show();
    m_analysis->setCurrentTab(7);

    // Use Qt logical pixels throughout, including the native window frame.
    create();
    auto *fit = new QTimer(this);
    fit->setSingleShot(true);
    for (auto *dock : {m_explorerDock, m_structureDock}) {
        auto *button = new QToolButton(this);
        button->setDefaultAction(dock->toggleViewAction());
        button->setText(dock == m_explorerDock ? tr("왼쪽 패널") : tr("오른쪽 패널"));
        button->setToolTip(button->text() + tr(" 접기 / 펼치기"));
        button->setObjectName(dock->objectName() + "Toggle");
        statusBar()->addPermanentWidget(button);
        connect(button, &QToolButton::clicked, fit, [this,fit,dock]{
            dock->setProperty("autoFolded", false);
            dock->setProperty("foldedForWidth", false);
            if (dock->isVisible() && screen()->availableGeometry().width()<560)
                (dock==m_explorerDock ? m_structureDock : m_explorerDock)->hide();
            fit->start();
        });
    }
    auto *reset = new QAction(tr("창 배치 초기화"), this);
    reset->setObjectName("ResetWindowLayout");
    reset->setShortcut(QKeySequence("Ctrl+Shift+R"));
    addAction(reset);
    auto *resetButton = new QToolButton(this);
    resetButton->setDefaultAction(reset);
    resetButton->setToolTip(tr("창 배치 초기화 (Ctrl+Shift+R)"));
    statusBar()->addPermanentWidget(resetButton);
    connect(reset, &QAction::triggered, this, [this, fit] {
        showNormal();
        m_outputDock->hide();
        m_explorerDock->show();
        m_structureDock->show();
        resizeDocks({m_explorerDock,m_structureDock},{280,208},Qt::Horizontal);
        const QRect area = screen()->availableGeometry();
        resize(QSize(1400,900).boundedTo(area.size()));
        move(area.center()-QPoint(width()/2,height()/2));
        fit->start();
    });
    connect(fit, &QTimer::timeout, this, [this] {
        if (!screen() || isMaximized() || isFullScreen() || isMinimized()) return;
        const QRect area = screen()->availableGeometry();
        const QSize border = frameGeometry().size() - size();
        const QSize room = area.size() - border;
        if (property("beforeFocusLayout").isValid()) return;
        if (room.width() < 560 && m_structureDock->isVisible() && m_explorerDock->isVisible()) {
            m_structureDock->hide();
            m_structureDock->setProperty("autoFolded", true);
        } else if (room.width() >= 560 && m_structureDock->property("autoFolded").toBool()) {
            m_structureDock->show();
            m_structureDock->setProperty("autoFolded", false);
        }
        layout()->activate();
        const bool compact = minimumSizeHint().width()>room.width() || minimumSizeHint().height()>room.height();
        layout()->setSizeConstraint(compact ? QLayout::SetNoConstraint : QLayout::SetDefaultConstraint);
        if (compact) setMinimumSize(minimumSizeHint().boundedTo(room));
        else setMinimumSize(0,0);
        resize(size().boundedTo(area.size() - border));
        const QRect frame = frameGeometry();
        move(qBound(area.left(), frame.left(), qMax(area.left(), area.right()-frame.width()+1)),
             qBound(area.top(), frame.top(), qMax(area.top(), area.bottom()-frame.height()+1)));
    });
    auto watchScreen = [fit](QScreen *target) {
        if (!target) return;
        QObject::connect(target, &QScreen::availableGeometryChanged, fit,
                         qOverload<>(&QTimer::start), Qt::UniqueConnection);
        fit->start();
    };
    connect(windowHandle(), &QWindow::screenChanged, this, [this,watchScreen,screenKey,previous=screenKey(screen())](QScreen *s) mutable {
        if (!s) return;
        if (previous!=screenKey(s) && isVisible() && !isMaximized() && !isMinimized() && !isFullScreen())
            QSettings().setValue(previous,size());
        previous=screenKey(s);
        const auto saved = QSettings().value(screenKey(s)).toSize();
        if (saved.isValid() && !isMaximized() && !isMinimized() && !isFullScreen()) resize(saved);
        watchScreen(s);
    });
    connect(windowHandle(), &QWindow::visibleChanged, this, [this,screenKey](bool visible){
        if (!visible && screen() && !isMaximized() && !isMinimized() && !isFullScreen())
            QSettings().setValue(screenKey(screen()), size());
    });
    connect(windowHandle(), &QWindow::visibleChanged, fit, [fit](bool visible) {
        if (visible) fit->start();
    });

    connect(windowHandle(), &QWindow::widthChanged, this, [this](int width) {
        if (!isVisible() || property("beforeFocusLayout").isValid()) return;
        if (width < 860 && m_structureDock->isVisible() && m_explorerDock->isVisible() &&
            !m_structureDock->isFloating()) {
            m_structureDock->setProperty("foldedForWidth", true);
            m_structureDock->hide();
        } else if (width >= 920 && m_structureDock->property("foldedForWidth").toBool()) {
            m_structureDock->setProperty("foldedForWidth", false);
            m_structureDock->show();
        }
    });
    auto *workspaceMenu = menuBar()->addMenu(tr("작업 공간"));
    auto *focus = workspaceMenu->addAction(tr("분자 집중 모드"));
    focus->setObjectName("FocusMolecule");
    focus->setCheckable(true);
    focus->setShortcut(QKeySequence(Qt::Key_F11));
    addAction(focus);
    connect(focus, &QAction::toggled, this, [this](bool enabled) {
        if (enabled) {
            setProperty("beforeFocusLayout", saveState());
            for (auto *dock : findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
                dock->hide();
            setStatus(tr("분자 집중 모드 · F11로 패널 복원"));
        } else {
            restoreState(property("beforeFocusLayout").toByteArray());
            setProperty("beforeFocusLayout", QVariant());
        }
    });
    connect(reset, &QAction::triggered, this, [this, focus] {
        QSignalBlocker guard(focus);
        focus->setChecked(false);
        setProperty("beforeFocusLayout", QVariant());
    });
    auto *restore = workspaceMenu->addAction(tr("마지막 문서와 시점 복원"));
    restore->setObjectName("RestoreLastWorkspace");
    auto *automatic = workspaceMenu->addAction(tr("시작할 때 마지막 문서 복원"));
    automatic->setCheckable(true);
    automatic->setChecked(settings.value("session/auto", false).toBool());
    connect(automatic, &QAction::toggled, this, [](bool on) { QSettings().setValue("session/auto", on); });
    auto restoreView = [this](const QString &file, bool ok) {
        if (file.isEmpty() || property("restoringFile").toString() != file) return;
        setProperty("restoringFile", QVariant());
        if (!ok || m_currentFile != file) return;
        QSettings saved;
        saved.beginGroup("session/last");
        if (saved.value("file").toString() != file) return;
        const int frame = saved.value("frame", -1).toInt();
        if (frame >= 0 && frame < m_data.frames.size()) showFrame(frame);
        m_analysis->setCurrentTab(saved.value("tab", 0).toInt());
        CameraState camera;
        camera.rotation = saved.value("rotation").value<QQuaternion>();
        camera.centerOffset = saved.value("offset").value<QVector3D>();
        camera.distance = saved.value("distance", 8).toFloat();
        camera.orthoScale = saved.value("scale", 5).toFloat();
        camera.perspective = saved.value("perspective").toBool();
        camera.perspectiveFov = saved.value("fov", 45).toFloat();
        m_view->setCameraState(camera);
        setStatus(tr("마지막 문서와 시점을 복원했습니다."));
    };
    connect(this, &MainWindow::documentLoaded, this, restoreView);
    connect(restore, &QAction::triggered, this, [this, restoreView] {
        const auto file = QSettings().value("session/last/file").toString();
        if (!QFileInfo(file).isFile()) {
            setStatus(tr("복원할 문서가 없거나 파일이 이동되었습니다."));
            return;
        }
        setProperty("restoringFile", file);
        openFile(file);
        if (m_currentFile == file && m_workspace->property("loadFinished").toBool())
            restoreView(file, true);
    });

    auto *search = workspaceMenu->addAction(tr("명령 검색…"));
    search->setObjectName("CommandSearch");
    search->setShortcut(QKeySequence("Ctrl+K"));
    addAction(search);
    connect(search, &QAction::triggered, this, [this, search] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("명령 검색"));
        dialog.resize(480, 390);
        auto *layout = new QVBoxLayout(&dialog);
        auto *input = new QLineEdit(&dialog);
        input->setPlaceholderText(tr("기능 이름 또는 단축키 입력"));
        auto *list = new QListWidget(&dialog);
        layout->addWidget(input);
        layout->addWidget(list);
        QVector<QPointer<QAction>> commands;
        for (auto *action : findChildren<QAction *>()) {
            if (action == search || action->menu() || action->isSeparator() || !action->isVisible()) continue;
            QString label = action->text().section('\t', 0, 0).remove('&').trimmed();
            if (label.isEmpty()) continue;
            if (auto *menu = qobject_cast<QMenu *>(action->parent()); menu && !menu->title().isEmpty())
                label.prepend(menu->title().remove('&') + "  ›  ");
            if (!action->shortcut().isEmpty()) label += "    " + action->shortcut().toString();
            auto *item = new QListWidgetItem(label, list);
            if (!action->isEnabled()) item->setFlags(Qt::NoItemFlags);
            commands.append(action);
        }
        auto filter = [list](const QString &query) {
            int first = -1;
            for (int row = 0; row < list->count(); ++row) {
                auto *item = list->item(row);
                item->setHidden(!item->text().contains(query.trimmed(), Qt::CaseInsensitive));
                if (first < 0 && !item->isHidden() && item->flags().testFlag(Qt::ItemIsEnabled)) first = row;
            }
            list->setCurrentRow(first);
        };
        connect(input, &QLineEdit::textChanged, &dialog, filter);
        connect(input, &QLineEdit::returnPressed, &dialog, &QDialog::accept);
        connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
        auto *down = new QShortcut(QKeySequence(Qt::Key_Down), input);
        down->setContext(Qt::WidgetShortcut);
        connect(down, &QShortcut::activated, list, [list] { list->setFocus(); });
        filter({});
        input->setFocus();
        if (dialog.exec() != QDialog::Accepted) return;
        const auto command = commands.value(list->currentRow());
        if (command && command->isEnabled() && command->isVisible()) command->trigger();
    });
    watchScreen(screen());
    updateWindowTitle();
}

MainWindow::~MainWindow() {
    if (m_mmProcess) {
        QProcess *process = m_mmProcess;
        m_mmProcess = nullptr;
        process->disconnect(this);
        process->kill();
        process->waitForFinished(3000);
        delete process;
    }
}

} // namespace youngcraft
