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
    m_explorerDock->show();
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
