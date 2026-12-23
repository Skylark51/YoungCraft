#include "ui/SidebarButton.h"
#include "ui/SidebarFlowLayout.h"
#include "app/MainWindow.h"
#include "ui/TransitionAnalysisIcon.h"

#include "export/ReactionCapture.h"
#include "render/MoleculeView.h"
#include "ui/AnalysisPanel.h"
#include "ui/StyleEditorDialog.h"
#include "settings/AppPattern.h"
#include "ui/DialogThemeSync.h"

#include <QActionGroup>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDockWidget>
#include <QFileInfo>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QFileDialog>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontComboBox>
#include <QSpinBox>
#include <QInputDialog>
#include <QMessageBox>

#include <algorithm>
#include <cmath>

namespace youngcraft {
namespace {
using uiPattern::drawMotif;

class AnalysisShortcutButton final : public QToolButton {
public:
    using QToolButton::QToolButton;
protected:
    bool event(QEvent *event) override {
        if (event->type() == QEvent::ShortcutOverride) {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->modifiers() == Qt::NoModifier &&
                (key->key() == Qt::Key_Space || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
                event->accept();
                return true;
            }
        }
        return QToolButton::event(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->modifiers() == Qt::NoModifier &&
            (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
            if (!event->isAutoRepeat()) click();
            event->accept();
            return;
        }
        QToolButton::keyPressEvent(event);
    }
};

class PatternToolBar final : public QToolBar {
public:
    explicit PatternToolBar(const QString &title,QWidget *parent):QToolBar(title,parent){}
    void setMotif(int motif) { m_motif=motif;setProperty("patternTemplate",motif);update(); }
    void setWorkflowLayout(const QList<QAction *> &ordered) {
        struct ExistingButton { QAction *wrapper; QToolButton *button; };
        QHash<QAction *, ExistingButton> existing;
        const auto previous = actions();
        for (auto *action : previous) {
            auto *button = qobject_cast<QToolButton *>(widgetForAction(action));
            if (!button) continue;
            auto *operation = button->defaultAction();
            if (!operation) operation = action;
            existing.insert(operation, {action, button});
            // Qt releases its generated buttons when removing the action.
            if (!qobject_cast<QWidgetAction *>(action)) {
                button->setObjectName({});
                button->setDefaultAction(nullptr);
            }
        }
        for (auto *action : previous) removeAction(action);
        setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        setIconSize(QSize(26, 26));
        setFixedHeight(60);
        int group = 0;
        for (auto *operation : ordered) {
            if (!operation) {
                m_separators.append(addSeparator());
                ++group;
                if (group == 4) {
                    auto *spacer = new QWidget(this);
                    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                    addWidget(spacer);
                }
                continue;
            }
            const auto old = existing.value(operation, {nullptr, nullptr});
            QToolButton *button = nullptr;
            QAction *wrapper = nullptr;
            if (qobject_cast<QWidgetAction *>(old.wrapper)) {
                button = old.button;
                wrapper = old.wrapper;
                addAction(wrapper);
            } else {
                button = new QToolButton(this);
                // Attach the menu first: replacing an existing menu action
                // can otherwise clear QToolButton's default action.
                if (operation->menu()) button->setMenu(operation->menu());
                button->setDefaultAction(operation);
                if (operation->menu()) {
                    button->setPopupMode(operation->isCheckable()
                        ? QToolButton::MenuButtonPopup : QToolButton::InstantPopup);
                }
                wrapper = addWidget(button);
            }
            const bool split = button->popupMode() == QToolButton::MenuButtonPopup && button->menu();
            button->setProperty("workflowTool", true);
            button->setProperty("sidebarButton", false);
            button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            button->setIconSize(QSize(26, 26));
            button->setFixedSize(split ? 68 : 54, 52);
            button->setFocusPolicy(Qt::StrongFocus);
            auto font = button->font();
            font.setPixelSize(10);
            font.setLetterSpacing(QFont::AbsoluteSpacing, -.5);
            button->setFont(font);
            button->setAccessibleName(sidebarButtonLabel(operation->iconText()));
            if (button->objectName().isEmpty())
                button->setObjectName(QStringLiteral("Toolbar%1Button").arg(operation->objectName()));
            // Only the widget action is hidden on resize; shared menu actions
            // and keyboard shortcuts keep their original visibility and state.
            wrapper->setText(operation->iconText());
            wrapper->setIcon(operation->icon());
            wrapper->setToolTip(operation->toolTip());
            connect(operation, &QAction::changed, wrapper, [operation, wrapper] {
                wrapper->setText(operation->iconText());
                wrapper->setIcon(operation->icon());
                wrapper->setToolTip(operation->toolTip());
            });
            if (!qobject_cast<QWidgetAction *>(old.wrapper))
                connect(wrapper, &QAction::triggered, operation, &QAction::trigger);
            const auto name = operation->objectName();
            const bool primary = name == "ToolbarPanels" || name == "ToolbarTheme" ||
                name == "NewStructure" || name == "OpenStructureFile" ||
                name == "ToggleDrawingTools" || name == "MMOptimizationAction" || name == "QMOptimizationAction";
            const bool secondary = name == "DetailedAnalysisAction" || name == "OpenMechanismAnimation" ||
                name == "ToggleOutputSource" || name == "ApplicationSettingsAction" || name == "YoungcraftHelpAction";
            m_items.append({wrapper, operation, button, group, primary ? 0 : secondary ? 2 : 1});
        }
        m_moreMenu = new QMenu(QStringLiteral("더보기"), this);
        m_moreMenu->setObjectName(QStringLiteral("ToolbarMoreMenu"));
        auto *more = new QToolButton(this);
        auto *moreOperation = new QAction(QStringLiteral("더보기"), this);
        moreOperation->setProperty("toolbarIconId", 36);
        moreOperation->setToolTip(QStringLiteral("창 너비에 맞춰 접힌 도구"));
        more->setDefaultAction(moreOperation);
        more->setObjectName(QStringLiteral("ToolbarMoreButton"));
        more->setProperty("workflowTool", true);
        more->setText(QStringLiteral("더보기"));
        more->setAccessibleName(QStringLiteral("더보기"));
        more->setToolTip(QStringLiteral("창 너비에 맞춰 접힌 도구"));
        more->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        more->setIconSize(QSize(26, 26));
        more->setFixedSize(54, 52);
        auto font = more->font();font.setPixelSize(10);more->setFont(font);
        more->setMenu(m_moreMenu);
        more->setPopupMode(QToolButton::InstantPopup);
        m_moreAction = addWidget(more);
        m_moreAction->setText(QStringLiteral("더보기"));
        connect(moreOperation, &QAction::changed, m_moreAction, [this, moreOperation] {
            m_moreAction->setIcon(moreOperation->icon());
            m_moreAction->setToolTip(moreOperation->toolTip());
        });
        m_moreAction->setVisible(false);
        scheduleLayout();
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QToolBar::resizeEvent(event);
        scheduleLayout();
    }
    void paintEvent(QPaintEvent *event) override {
        QToolBar::paintEvent(event);
        if(m_motif<0)return;
        QPainter painter(this);uiPattern::paintBackdrop(painter,this,false);
    }
private:
    struct Item { QAction *wrapper; QAction *operation; QToolButton *button; int group; int priority; };
    QList<Item> m_items;
    QList<QAction *> m_separators;
    QAction *m_moreAction = nullptr;
    QMenu *m_moreMenu = nullptr;
    bool m_layoutPending = false;
    void scheduleLayout() {
        if (m_layoutPending || !m_moreAction) return;
        m_layoutPending = true;
        QTimer::singleShot(0, this, [this] { m_layoutPending = false; fitWorkflow(); });
    }
    void fitWorkflow() {
        QList<bool> visible(m_items.size(), true);
        const auto requiredWidth = [&] {
            int result = 24, lastGroup = -1;
            bool hidden = false;
            for (int i = 0; i < m_items.size(); ++i) {
                if (!visible[i]) { hidden = true;continue; }
                if (lastGroup >= 0 && lastGroup != m_items[i].group) result += 16;
                lastGroup = m_items[i].group;
                result += m_items[i].button->width();
            }
            return result + (hidden ? 54 : 0);
        };
        for (int priority = 2; priority > 0 && requiredWidth() > width(); --priority)
            for (int i = m_items.size() - 1; i >= 0 && requiredWidth() > width(); --i)
                if (m_items[i].priority == priority) visible[i] = false;
        m_moreMenu->clear();
        bool groupVisible[5] = {};
        bool hidden = false;
        for (int i = 0; i < m_items.size(); ++i) {
            auto &item = m_items[i];
            item.wrapper->setVisible(visible[i]);
            if (visible[i]) { groupVisible[item.group] = true;continue; }
            hidden = true;
            if (item.button->menu() && item.button->popupMode() == QToolButton::MenuButtonPopup) {
                auto *menu = m_moreMenu->addMenu(item.operation->icon(), item.operation->iconText());
                menu->addAction(item.operation);
                menu->addSeparator();
                for (auto *action : item.button->menu()->actions())
                    if (action != item.operation) menu->addAction(action);
            } else m_moreMenu->addAction(item.operation);
        }
        bool preceding = groupVisible[0];
        for (int i = 0; i < m_separators.size(); ++i) {
            m_separators[i]->setVisible(preceding && groupVisible[i + 1]);
            preceding = preceding || groupVisible[i + 1];
        }
        m_moreAction->setVisible(hidden);
    }
    int m_motif=-1;
};

QIcon motifIcon(int motif) {
    QPixmap pix(56,56);pix.fill(Qt::transparent);
    QPainter p(&pix);p.scale(2,2);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#bcc9d0"),1));p.setBrush(QColor("#fbfcfd"));
    p.drawRoundedRect(QRectF(1,1,26,26),5,5);
    QPainterPath clip;clip.addRoundedRect(QRectF(2,2,24,24),4,4);p.setClipPath(clip);
    if(motif==0){p.translate(2,2);p.scale(.25,.25);drawMotif(p,QRect(0,0,96,96),motif,QColor("#617e8d"));}
    else drawMotif(p,QRect(2,2,24,24),motif,QColor("#617e8d"));p.end();
    pix.setDevicePixelRatio(2);return QIcon(pix);
}

QIcon actionIcon(int id, const QColor &ink=QColor("#2874b8")) {
    QPixmap pix(64,64); pix.fill(Qt::transparent);
    QPainter p(&pix); p.setRenderHint(QPainter::Antialiasing); p.scale(2,2);
    p.setPen(QPen(ink,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch(id) {
    case 37: {
        QPainterPath palette;
        palette.moveTo(16, 29);
        palette.cubicTo(-2, 29, -2, 3, 16, 3);
        palette.cubicTo(32, 3, 34, 23, 23, 21);
        palette.cubicTo(14, 19, 24, 29, 16, 29);
        p.drawPath(palette);
        p.setPen(Qt::NoPen);
        const auto paint = [&p](int x, int y, QColor color) {
            p.setBrush(color);
            p.drawEllipse(QPointF(x, y), 2.6, 2.6);
        };
        paint(9, 18, QColor("#3296df"));
        paint(11, 11, QColor("#19b992"));
        paint(18, 9, QColor("#efad23"));
        paint(24, 14, QColor("#ed6476"));
        break;
    }
    case 36:
        p.setBrush(ink);p.setPen(Qt::NoPen);
        for (int x : {7,16,25}) p.drawEllipse(QPointF(x,16),2,2);
        break;
    case 35:
        p.drawLine(8, 9, 14, 17);
        p.drawEllipse(QPointF(6, 6), 3, 3);
        p.drawEllipse(QPointF(16, 20), 3, 3);
        p.drawLine(19, 7, 29, 7);
        p.drawLine(21, 13, 29, 13);
        p.drawLine(22, 19, 29, 19);
        break;
    case 34: {p.drawEllipse(QPointF(16,16),13,13);QFont f=p.font();f.setPixelSize(22);f.setBold(true);p.setFont(f);p.drawText(QRectF(2,2,28,28),Qt::AlignCenter,QStringLiteral("?"));break;}
    case 33: p.drawRoundedRect(QRectF(3,4,26,24),2,2);p.drawLine(3,10,29,10);p.drawLine(3,23,29,23);
        p.drawPolyline(QPolygonF{{13,13},{21,17},{13,21},{13,13}});break;
    case 0: p.drawRoundedRect(QRectF(6,3,20,26),2,2);p.drawLine(11,16,21,16);p.drawLine(16,11,16,21);break;
    case 1: {QPainterPath path;path.moveTo(3,26);path.lineTo(3,8);path.lineTo(12,8);path.lineTo(15,11);path.lineTo(29,11);path.lineTo(26,26);path.closeSubpath();p.drawPath(path);p.drawLine(4,16,27,16);break;}
    case 2: p.drawLine(7,24,23,8);p.drawLine(10,27,26,11);p.drawLine(23,8,26,11);p.drawLine(7,24,6,28);p.drawLine(6,28,10,27);p.drawLine(4,29,28,29);break;
    case 3: p.drawLine(7,9,16,21);p.drawLine(16,21,26,7);p.drawEllipse(QPointF(7,9),4,4);p.drawEllipse(QPointF(16,21),4,4);p.drawEllipse(QPointF(26,7),3,3);p.drawLine(21,28,29,28);p.drawLine(29,28,26,25);break;
    case 4: p.drawRect(3,3,20,20);p.drawRect(9,9,20,20);p.drawEllipse(QPointF(23,15),2,2);p.drawPolyline(QPolygonF{QPointF(10,26),QPointF(16,19),QPointF(21,24),QPointF(25,20),QPointF(28,24)});break;
    case 5: // Three aligned panels and adjustable guides: a tailored capture.
        p.drawRoundedRect(QRectF(3,4,26,18),2,2);
        p.drawLine(11,4,11,22);p.drawLine(21,4,21,22);
        p.drawPolyline(QPolygonF{{13,14},{15,10},{17,16},{19,12}});
        p.drawLine(3,28,29,28);p.setBrush(ink);
        p.drawEllipse(QPointF(10,28),2,2);p.drawEllipse(QPointF(23,28),2,2);break;
    case 6: case 7: p.drawLine(5,6,5,25);p.drawLine(15,6,15,25);p.drawLine(5,15,15,15);p.drawLine(21,16,29,16);if(id==7)p.drawLine(25,12,25,20);break;
    case 8: p.drawEllipse(QPointF(16,16),8,8);p.drawLine(16,2,16,11);p.drawLine(16,21,16,30);p.drawLine(2,16,11,16);p.drawLine(21,16,30,16);break;
    case 9: {QPainterPath path;path.moveTo(2,16);path.quadTo(16,-2,30,16);path.quadTo(16,34,2,16);p.drawPath(path);p.drawEllipse(QPointF(16,16),5,5);break;}
    case 11: case 23: p.drawRoundedRect(QRectF(3,4,26,24),2,2);p.drawLine(12,4,12,28);p.drawLine(6,10,9,10);p.drawLine(6,15,9,15);p.drawLine(6,20,9,20);break;
    case 12: p.drawLine(8,23,16,9);p.drawLine(16,9,26,21);p.drawLine(8,23,26,21);p.drawEllipse(QPointF(8,23),3,3);p.drawEllipse(QPointF(16,9),4,4);p.drawEllipse(QPointF(26,21),3,3);break;
    case 13: {QPainterPath path;path.moveTo(2,16);for(int x=2;x<=30;++x)path.lineTo(x,16+8*std::sin((x-2)*3.141592653589793/7));p.drawPath(path);break;}
    case 14: p.drawLine(4,4,4,28);p.drawLine(4,28,29,28);p.drawPolyline(QPolygonF{{7,9},{12,21},{17,24},{22,21},{28,9}});for(const auto &point:QPolygonF{{7,9},{17,24},{28,9}})p.drawEllipse(point,2,2);break;
    case 15: {QPainterPath path;path.moveTo(3,25);path.cubicTo(10,25,10,7,16,7);path.cubicTo(22,7,22,25,29,25);p.drawPath(path);p.drawEllipse(QPointF(16,7),2,2);break;}
    case 16: p.drawLine(3,26,29,26);p.drawLine(5,7,27,7);p.drawLine(16,22,16,11);p.drawLine(12,15,16,11);p.drawLine(20,15,16,11);p.drawLine(7,26,7,20);p.drawLine(25,26,25,16);break;
    case 17: p.drawEllipse(QPointF(12,13),7,7);p.drawLine(10,13,14,13);p.drawLine(12,11,12,15);p.drawLine(23,10,29,10);p.drawLine(23,16,29,16);p.drawLine(5,26,29,26);p.drawLine(5,22,5,29);p.drawLine(17,22,17,29);break;
    case 18: p.save();p.translate(16,16);p.rotate(-35);p.drawEllipse(QRectF(-12,-6,12,12));p.drawEllipse(QRectF(0,-6,12,12));p.restore();p.drawEllipse(QPointF(16,16),2,2);break;
    case 19: {p.drawRoundedRect(QRectF(1.5,4,29,24),3,3);QFont font=p.font();font.setFamily(QStringLiteral("Segoe UI"));font.setBold(true);font.setPixelSize(12);p.setFont(font);p.drawText(QRectF(1,4,30,24),Qt::AlignCenter,QStringLiteral("XYZ"));break;}
    case 22: p.save();p.translate(16,16);for(int a:{0,60,120}){p.save();p.rotate(a);p.drawEllipse(QRectF(-13,-5,26,10));p.restore();}p.setBrush(ink);p.drawEllipse(QPointF(0,0),2,2);p.restore();break;
    case 21: p.drawRoundedRect(QRectF(5,2,22,28),2,2);p.drawLine(10,9,22,9);p.drawLine(10,15,22,15);p.drawLine(10,21,18,21);break;
    case 24: { // A reference book and reaction-path nodes.
        p.drawRoundedRect(QRectF(3,4,26,24),2,2);p.drawLine(16,4,16,28);
        p.drawLine(7,10,12,10);p.drawLine(7,15,12,15);
        p.drawPolyline(QPolygonF{{19,22},{23,12},{27,18}});
        p.drawEllipse(QPointF(19,22),1,1);p.drawEllipse(QPointF(23,12),1,1);
        p.drawEllipse(QPointF(27,18),1,1);break;
    }
    case 25: p.drawRoundedRect(QRectF(3,4,26,24),2,2);p.drawLine(21,4,21,28);p.drawLine(24,10,26,10);p.drawLine(24,15,26,15);p.drawLine(24,20,26,20);break;
    case 26: p.drawRoundedRect(QRectF(3,4,26,24),2,2);p.drawLine(3,19,29,19);p.drawLine(8,24,24,24);break;
    case 27: p.drawLine(16,3,16,29);p.drawLine(3,16,29,16);
        p.drawPolyline(QPolygonF{{12,7},{16,3},{20,7}});p.drawPolyline(QPolygonF{{25,12},{29,16},{25,20}});
        p.drawPolyline(QPolygonF{{12,25},{16,29},{20,25}});p.drawPolyline(QPolygonF{{7,12},{3,16},{7,20}});break;
    case 28: p.drawRoundedRect(QRectF(6,13,20,15),2,2);p.drawArc(QRectF(10,3,12,20),0,180*16);p.drawLine(16,18,16,23);break;
    case 29: p.drawLine(5,7,27,7);p.drawLine(5,16,27,16);p.drawLine(5,25,27,25);
        p.setBrush(ink);p.drawEllipse(QPointF(12,7),3,3);p.drawEllipse(QPointF(22,16),3,3);p.drawEllipse(QPointF(15,25),3,3);break;
    case 30: p.drawPolyline(QPolygonF{{4,11},{12,6},{20,11},{20,21},{12,26},{4,21},{4,11}});
        p.drawLine(20,11,27,6);p.drawLine(20,21,27,26);p.drawEllipse(QPointF(28,5),2,2);p.drawEllipse(QPointF(28,27),2,2);break;
    case 31: p.drawLine(4,5,13,5);p.drawLine(4,5,4,14);p.drawLine(28,5,19,5);p.drawLine(28,5,28,14);
        p.drawLine(4,27,13,27);p.drawLine(4,27,4,18);p.drawLine(28,27,19,27);p.drawLine(28,27,28,18);
        p.drawEllipse(QPointF(16,16),5,5);break;
    case 32: p.drawPolyline(QPolygonF{{12,10},{5,10},{5,28},{27,28},{27,10},{20,10}});
        p.drawLine(16,20,16,3);p.drawPolyline(QPolygonF{{11,8},{16,3},{21,8}});break;
    case 20: {
        p.drawEllipse(QPointF(12, 15), 9, 9);
        QFont font = p.font();
        font.setBold(true);
        font.setPixelSize(13);
        p.setFont(font);
        p.drawText(QRectF(3, 6, 18, 18), Qt::AlignCenter, QStringLiteral("C"));
        p.drawText(QRectF(21, 3, 10, 17), Qt::AlignCenter, QStringLiteral("1"));
        p.drawPolyline(QPolygonF{{21, 24}, {25, 28}, {29, 24}});
        break;
    }
    default: p.drawRoundedRect(QRectF(3,8,17,10),5,5);p.drawRoundedRect(QRectF(12,15,17,10),5,5);p.drawLine(12,16,20,16);break;
    }
    p.end();
    if(id==2 || id==9) {
        // Center the actual glyph, including asymmetric pencil strokes, within its bitmap.
        const auto pixels=pix.toImage();QRect bounds;
        for(int y=0;y<pixels.height();++y)for(int x=0;x<pixels.width();++x)
            if(qAlpha(pixels.pixel(x,y)))bounds=bounds.united(QRect(x,y,1,1));
        if(!bounds.isEmpty()) {
            QPixmap centered(pix.size());centered.fill(Qt::transparent);QPainter align(&centered);
            align.drawPixmap(QPoint((pix.width()-bounds.width())/2-bounds.x(),(pix.height()-bounds.height())/2-bounds.y()),pix);
            align.end();pix=centered;
        }
    }
    pix.setDevicePixelRatio(2);
    QIcon icon(pix);
    QPixmap checked=pix;
    QPainter tint(&checked);
    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
    tint.fillRect(checked.rect(),Qt::white);
    tint.end();
    icon.addPixmap(checked,QIcon::Normal,QIcon::On);
    icon.addPixmap(checked,QIcon::Active,QIcon::On);
    return icon;
}
}


void MainWindow::createToolBar() {
    auto *toolbar = new PatternToolBar(QStringLiteral("주 도구 모음"), this);
    toolbar->setObjectName(QStringLiteral("MainToolBar"));
    toolbar->setMovable(false);
    toolbar->setAllowedAreas(Qt::TopToolBarArea);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->setIconSize(QSize(sidebarIconSize, sidebarIconSize));
    addToolBar(toolbar);

    const auto addCommonAction = [this, toolbar](const char *name, const QString &label, int icon) {
        auto *action = findChild<QAction *>(QString::fromLatin1(name));
        action->setIconText(label);
        action->setProperty("toolbarIconId", icon);
        toolbar->addAction(action);
    };
    // The main half runs the common action immediately; the arrow exposes related routes.
    // Keep the shared QAction menu-free so its original menu path and shortcut still run directly.
    const auto addSplitButton = [toolbar](QAction *action, QMenu *menu, const char *name, int icon) {
        action->setProperty("toolbarIconId", icon);
        auto *button = new QToolButton(toolbar);
        button->setObjectName(QString::fromLatin1(name));
        button->setProperty("workflowSplit", true);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setDefaultAction(action);
        button->setMenu(menu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
        button->setFixedSize(sidebarButtonSize + 16, sidebarButtonSize);
        button->setIconSize(QSize(sidebarIconSize, sidebarIconSize));
        button->setFocusPolicy(Qt::StrongFocus);
        button->setAccessibleName(action->text());
        auto *wrapper = toolbar->addWidget(button);
        // An overflow menu activates the QWidgetAction rather than its button.
        QObject::connect(wrapper, &QAction::triggered, action, &QAction::trigger);
        return button;
    };
    addCommonAction("NewStructure", QStringLiteral("새 구조"), 0);
    auto *drawing = new QAction(QStringLiteral("그리기 도구"), this);
    drawing->setObjectName(QStringLiteral("ToggleDrawingTools"));
    drawing->setIconText(QStringLiteral("그리기"));
    drawing->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
    drawing->setAutoRepeat(false);
    drawing->setCheckable(true);
    drawing->setToolTip(QStringLiteral("그리기 (Ctrl+E) · 클릭하면 바로 그리기 · 화살표: 원소·결합·새 구조"));
    connect(drawing, &QAction::triggered, this, [this](bool enabled) {
        if (enabled || !m_structureDock->isVisible() || m_structureTabs->currentIndex() != 1 ||
            m_workspace->currentWidget() != m_moleculeWorkspace) activateDrawingTool();
        else setDrawingMode(false);
    });
    auto *drawingMenu = new QMenu(QStringLiteral("그리기 도구"), this);
    drawingMenu->setObjectName(QStringLiteral("DrawingToolsMenu"));
    drawingMenu->setToolTipsVisible(true);
    drawingMenu->addAction(drawing);
    drawingMenu->addAction(findChild<QAction *>(QStringLiteral("NewStructure")));
    auto *selection = drawingMenu->addAction(QStringLiteral("선택·회전으로 전환"), this, [this] {
        setDrawingMode(false);
        m_view->setFocus();
    });
    selection->setObjectName(QStringLiteral("DrawingSelectMode"));
    drawingMenu->addSection(QStringLiteral("바로 그리기 · 원소"));
    for (const QString &symbol : {QStringLiteral("C"), QStringLiteral("N"), QStringLiteral("O"), QStringLiteral("H")}) {
        auto *action = drawingMenu->addAction(symbol, this, [this, symbol] {
            activateDrawingTool();
            m_drawElement->setCurrentText(symbol);
            m_view->setDrawingElement(atomicNumberFor(symbol));
        });
        action->setObjectName(QStringLiteral("DrawingElement_%1").arg(symbol));
    }
    drawingMenu->addSection(QStringLiteral("바로 그리기 · 결합"));
    const QStringList bondNames{QStringLiteral("단일 결합"), QStringLiteral("이중 결합"),
                               QStringLiteral("삼중 결합"), QStringLiteral("방향족 결합")};
    for (int i = 0; i < bondNames.size(); ++i) {
        auto *action = drawingMenu->addAction(bondNames[i], this, [this, i] {
            activateDrawingTool();
            m_drawBondOrder->setCurrentIndex(i);
        });
        action->setObjectName(QStringLiteral("DrawingBond_%1").arg(i + 1));
    }
    auto *drawingButton = addSplitButton(drawing, drawingMenu, "ToolbarDrawingButton", 2);
    drawingButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    drawingButton->setFixedWidth(104);
    drawingButton->setAccessibleName(QStringLiteral("그리기 도구"));
    findChild<QMenu *>(QStringLiteral("EditMenu"))->insertAction(
        findChild<QMenu *>(QStringLiteral("EditBuildMenu"))->menuAction(), drawing);
    auto *openMenu = new QMenu(QStringLiteral("열기"), this);
    openMenu->setObjectName(QStringLiteral("ToolbarOpenMenu"));
    openMenu->setToolTipsVisible(true);
    openMenu->addAction(findChild<QAction *>(QStringLiteral("OpenStructureFile")));
    openMenu->addAction(findChild<QAction *>(QStringLiteral("OpenMultipleFiles")));
    openMenu->addAction(findChild<QAction *>(QStringLiteral("OpenOrbitalFile")));
    openMenu->addSection(QStringLiteral("최근 파일"));
    auto *openButton = addSplitButton(findChild<QAction *>(QStringLiteral("OpenStructureFile")),
        openMenu, "ToolbarOpenButton", 1);
    openButton->setToolTip(QStringLiteral("파일 열기 (Ctrl+O) · 화살표: 여러 파일·오비탈·최근 파일"));
    // Recent-file actions are also reused directly, saving a submenu step from the toolbar.
    connect(openMenu, &QMenu::aboutToShow, this, [this, openMenu] {
        for (auto *action : openMenu->actions())
            if (action->property("toolbarRecentFile").toBool()) openMenu->removeAction(action);
        for (auto *action : m_recentMenu->actions()) {
            action->setProperty("toolbarRecentFile", true);
            openMenu->addAction(action);
        }
    });
    addCommonAction("ProjectLibraryAction", QStringLiteral("프로젝트"), 24);
    auto *projectAction = findChild<QAction *>(QStringLiteral("ProjectLibraryAction"));
    auto *projectButton = qobject_cast<QToolButton *>(toolbar->widgetForAction(projectAction));
    projectButton->setObjectName(QStringLiteral("ToolbarProjectLibraryActionButton"));
    projectButton->setProperty("workflowLabeled", true);
    projectButton->setProperty("compactToolbarWidth", sidebarButtonSize);
    projectButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    projectButton->setFixedHeight(sidebarButtonSize);
    projectButton->setIconSize(QSize(sidebarIconSize, sidebarIconSize));
    projectButton->setAccessibleName(QStringLiteral("프로젝트"));
    projectButton->setToolTip(QStringLiteral("프로젝트·반응 경로 관리 (Ctrl+Shift+P)"));
    auto *libraryMenu = new QMenu(QStringLiteral("구조 라이브러리"), this);
    libraryMenu->setObjectName(QStringLiteral("ToolbarLibraryMenu"));
    auto *insertFragment = findChild<QAction *>(QStringLiteral("InsertFragmentAction"));
    libraryMenu->addAction(insertFragment);
    libraryMenu->addAction(QStringLiteral("BIOCC 리간드…"), this, [this] { openFragmentBrowser(true); })
        ->setObjectName(QStringLiteral("OpenLabLigandsAction"));
    libraryMenu->addAction(QStringLiteral("금속–리간드–산소 조합…"), this, &MainWindow::buildLabComplex)
        ->setObjectName(QStringLiteral("BuildLabComplexAction"));
    libraryMenu->addAction(findChild<QAction *>(QStringLiteral("ReplaceLigandTemplate")));
    insertFragment->setIconText(QStringLiteral("라이브러리"));
    auto *libraryButton = addSplitButton(insertFragment, libraryMenu, "ToolbarLibraryButton", 30);
    libraryButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    libraryButton->setProperty("compactToolbarWidth", sidebarButtonSize + 16);
    libraryButton->setMinimumWidth(0);
    libraryButton->setMaximumWidth(QWIDGETSIZE_MAX);
    libraryButton->setToolTip(QStringLiteral("fragment / 리간드 라이브러리 / 화살표: 리간드 교체와 금속 복합체"));
    toolbar->addSeparator();
    addCommonAction("MMOptimizationAction", QStringLiteral("MM 최적화"), 3);
    addCommonAction("QMOptimizationAction", QStringLiteral("xTB"), 22);
    toolbar->addSeparator();
    addCommonAction("CopyStructureImage", QStringLiteral("이미지 복사"), 4);

    const auto addPopup = [this, toolbar](const QString &title, const QString &name, int iconId) {
        auto *action = new QAction(title, toolbar);
        action->setObjectName(name);
        action->setProperty("toolbarIconId", iconId);
        action->setMenu(new QMenu(title, this));
        toolbar->addAction(action);
        auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(action));
        button->setPopupMode(QToolButton::InstantPopup);
        return action;
    };
    auto *exportMenu = findChild<QMenu *>(QStringLiteral("ToolbarExportMenu"));
    exportMenu->menuAction()->setObjectName(QStringLiteral("ToolbarExport"));
    auto *saveImage = findChild<QAction *>(QStringLiteral("SaveImageDirect"));
    auto *exportButton = addSplitButton(saveImage, exportMenu, "ToolbarExportButton", 32);
    exportButton->setToolTip(QStringLiteral("그림 저장 (Ctrl+Q) · 화살표: 좌표·캡처·애니메이션·PowerPoint"));
    exportMenu->setToolTipsVisible(true);
    exportMenu->addAction(findChild<QAction *>(QStringLiteral("CopyStructureImage")));
    exportMenu->addSeparator();
    exportMenu->addAction(findChild<QAction *>(QStringLiteral("SaveStructureImage")));
    exportMenu->addSeparator();
    exportMenu->addAction(findChild<QAction *>(QStringLiteral("OpenMultiCapture")));
    auto *ircCapture=findChild<QAction *>(QStringLiteral("CustomStructureCapture"));
    ircCapture->setText(QStringLiteral("IRC·TS 맞춤 캡처…"));
    exportMenu->addAction(ircCapture);
    connect(exportMenu, &QMenu::aboutToShow, this, [this, ircCapture] {
        const auto paths = ReactionCapture::companionPaths(m_currentFile);
        QString reason;
        if (paths.isEmpty() || m_view->molecule().isEmpty()) {
            reason = QStringLiteral("-freq-ts-freq.out 파일을 열어야 합니다.");
        } else {
            const auto mode = std::find_if(m_data.frequencies.cbegin(), m_data.frequencies.cend(),
                [](const FrequencyMode &frequency) { return frequency.imaginary || frequency.wavenumber < 0; });
            if (mode == m_data.frequencies.cend() || mode->displacement.size() != m_data.molecule.atoms.size())
                reason = QStringLiteral("유효한 허수 진동 모드가 필요합니다.");
            else if (!std::all_of(paths.cbegin(), paths.cend(), [](const QString &path) { return QFileInfo(path).isFile(); }))
                reason = QStringLiteral("같은 폴더에 정방향·역방향 IRC 결과 파일이 필요합니다.");
        }
        ircCapture->setEnabled(reason.isEmpty());
        ircCapture->setText(reason.isEmpty() ? QStringLiteral("IRC·TS 캡처…")
            : QStringLiteral("IRC·TS 캡처 · %1").arg(reason));
    });

    exportMenu->addSeparator();
    exportMenu->addAction(findChild<QAction *>("CopyTSAnimation"));
    exportMenu->addAction(findChild<QAction *>("ExportAnimationAction"));
    auto *mechanism = findChild<QAction *>("OpenMechanismAnimation");
    mechanism->setText(QStringLiteral("애니메이션·PowerPoint 제작…"));
    exportMenu->addAction(mechanism);
    auto *captureMenu=findChild<QMenu *>("EditCaptureMenu");
    for(auto *action:exportMenu->actions())captureMenu->removeAction(action);
    auto *editMenu=findChild<QMenu *>("EditMenu");editMenu->removeAction(captureMenu->menuAction());
    // Keep shortcuts active even when the duplicate menu path is removed.
    for(auto *action:captureMenu->actions())addAction(action);
    for(auto *action:exportMenu->actions())addAction(action);
    addAction(findChild<QAction *>("CopyStructureImage"));
    auto *orbitalMenu=findChild<QMenu *>("OrbitalToolsMenu");
    orbitalMenu->menuAction()->setObjectName("ToolbarOrbitals");
    orbitalMenu->menuAction()->setProperty("toolbarIconId",18);
    toolbar->addAction(orbitalMenu->menuAction());
    qobject_cast<QToolButton *>(toolbar->widgetForAction(orbitalMenu->menuAction()))->setPopupMode(QToolButton::InstantPopup);
    addCommonAction("ApplicationSettingsAction",QStringLiteral("환경설정"),29);

    auto *viewMenu = findChild<QMenu *>(QStringLiteral("ViewMenu"));
    toolbar->addSeparator();
    const auto addDockToggle = [toolbar](QDockWidget *dock, const QString &name, const QString &label, int iconId) {
        auto *action = dock->toggleViewAction();
        action->setObjectName(name);
        action->setIconText(label);
        action->setToolTip(label);
        action->setProperty("toolbarIconId", iconId);
        toolbar->addAction(action);
    };
    addDockToggle(m_explorerDock, QStringLiteral("ToggleResultsSidebar"), QStringLiteral("결과 패널"), 11);
    addDockToggle(m_structureDock, QStringLiteral("ToggleStructureSidebar"), QStringLiteral("구조 패널"), 25);

    auto *detail = addPopup(QStringLiteral("상세 분석"), QStringLiteral("DetailedAnalysisAction"), 35);
    detail->setToolTip(QStringLiteral("상세 분석 · 구조 위에 스핀, NBO 전하, 결합 길이 표시"));
    detail->setCheckable(true);
    qobject_cast<QToolButton *>(toolbar->widgetForAction(detail))->setPopupMode(QToolButton::MenuButtonPopup);
    auto *detailMenu = detail->menu();
    auto *labelsAction = detailMenu->addAction(QStringLiteral("상세 분석 주석 표시"), detail, &QAction::trigger);
    labelsAction->setCheckable(true);
    detailMenu->addSeparator();
    const auto addFragmentOption = [this, detailMenu](const char *name, const QString &label, MoleculeView::FragmentDisplay display) {
        auto *option = detailMenu->addAction(label, this, [this, display] {
            if (display == MoleculeView::FragmentDisplay::All) {
                m_view->setAnalysisFragment(display);
                return;
            }
            const auto selected = m_view->analysisSelection();
            if (selected.isEmpty()) {
                setStatus(QStringLiteral("유지할 fragment의 원자를 선택하세요. 연결된 fragment는 원자를 더블클릭하면 선택됩니다."));
                return;
            }
            m_workspace->setCurrentWidget(m_moleculeWorkspace);
            m_view->setAnalysisFragment(display, selected);
        });
        option->setObjectName(QString::fromLatin1(name));
    };
    addFragmentOption("AnalysisHideOtherFragments", QStringLiteral("선택한 fragment 외 숨기기"), MoleculeView::FragmentDisplay::HideOthers);
    addFragmentOption("AnalysisFadeOtherFragments", QStringLiteral("선택한 fragment 외 반투명"), MoleculeView::FragmentDisplay::FadeOthers);
    addFragmentOption("AnalysisRestoreFragments", QStringLiteral("fragment 강조 해제"), MoleculeView::FragmentDisplay::All);
    connect(detailMenu, &QMenu::aboutToShow, labelsAction, [this, labelsAction] {
        labelsAction->setChecked(m_view->detailedAnalysis());
    });
    connect(detail, &QAction::triggered, this, &MainWindow::setDetailedAnalysisEnabled);

    const auto addButton = [](QAction *action, QWidget *parent) {
        auto *button = new QToolButton(parent);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        sizeSidebarButton(button);
        button->setAccessibleName(action->text());
        button->setDefaultAction(action);
        if (action->menu()) button->setPopupMode(QToolButton::InstantPopup);
        return button;
    };
    const auto addAnalysisButton = [](QAction *action, QWidget *parent) {
        auto *button = new AnalysisShortcutButton(parent);
        button->setDefaultAction(action);
        button->setProperty("sidebarButton", true);
        button->setProperty("analysisNavigation", true);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize(QSize(26, 26));
        button->setFixedSize(60, 56);
        button->setFocusPolicy(Qt::StrongFocus);
        auto font = button->font();
        font.setPixelSize(10);
        button->setFont(font);
        button->setAccessibleName(sidebarButtonLabel(action->iconText()));
        button->setAccessibleDescription(action->toolTip());
        return button;
    };

    m_analysisMenu = viewMenu->addMenu(QStringLiteral("분석 종류"));
    auto *analysisGroup = new QActionGroup(m_analysisMenu);
    auto *analysisGrid = new SidebarFlowLayout(m_analysisShortcuts);
    analysisGrid->setObjectName("AnalysisShortcutFlow");
    analysisGrid->setContentsMargins(0, 0, 0, 0);
    analysisGrid->setSpacing(4);
    const QStringList labels = {QStringLiteral("구조"), QStringLiteral("진동"),
        QStringLiteral("Scan"), QStringLiteral("IRC"), QStringLiteral("TD-DFT"),
        QStringLiteral("원자 속성"), QStringLiteral("궤도"), QStringLiteral("좌표")};
    const auto titles = m_analysis->tabTitles();
    for (int i = 0; i < titles.size(); ++i) {
        auto *action = m_analysisMenu->addAction(labels[i], this, [this, i] {
            m_explorerDock->show();
            m_analysis->setCurrentTab(i);
        });
        action->setObjectName(QStringLiteral("AnalysisPanelTab%1").arg(i));
        action->setToolTip(i == 0 ? QStringLiteral("분자 구조 보기 / 최적화 결과") : titles[i]);
        action->setProperty("analysisTab", i);
        action->setProperty("toolbarIconId", 12 + i);
        action->setCheckable(true);
        analysisGroup->addAction(action);
        auto *button = addAnalysisButton(action, m_analysisShortcuts);
        button->setObjectName(QStringLiteral("AnalysisShortcut%1").arg(i));
        analysisGrid->addWidget(button);
        if(i==4) {
            auto *ntoAction=m_analysisMenu->addAction(transitionAnalysisIcon(),QStringLiteral("NTO · Hole / Particle"),this,[this]{
                m_explorerDock->show();m_analysis->showTransitionAnalysis();
            });
            ntoAction->setObjectName(QStringLiteral("NtoAnalysisShortcutAction"));
            ntoAction->setIconText(QStringLiteral("NTO"));
            ntoAction->setToolTip(QStringLiteral("NTO 분석 · Hole / Particle · 저장 NTO 또는 TD 전이 계수"));
            auto *ntoButton=addAnalysisButton(ntoAction,m_analysisShortcuts);
            ntoButton->setObjectName(QStringLiteral("NtoAnalysisShortcut"));
            analysisGrid->addWidget(ntoButton);
        }
    }
    auto *output = m_outputDock->toggleViewAction();
    output->setObjectName(QStringLiteral("ToggleOutputSource"));
    output->setToolTip(QStringLiteral("Output 원문 · 결과 출처 확인 / Ctrl+F 검색"));
    output->setProperty("toolbarIconId", 26);
    viewMenu->addAction(output);
    connect(output, &QAction::triggered, this, [this](bool visible) { if (visible) updateOutputSource(); });
    auto *navigator = viewMenu->addAction(QStringLiteral("계산 결과 탐색 트리"));
    navigator->setObjectName(QStringLiteral("ToggleResultNavigator"));
    navigator->setCheckable(true);
    navigator->setChecked(QSettings().value(QStringLiteral("ui/showResultNavigator"), false).toBool());
    connect(navigator, &QAction::toggled, this, [this](bool visible) {
        QSettings().setValue(QStringLiteral("ui/showResultNavigator"), visible);
        for (auto *sidebar : m_sidebars->findChildren<QTreeWidget *>()) {
            auto *panel=sidebar->parentWidget()->findChild<AnalysisPanel*>();
            sidebar->setVisible(visible && (!panel || (panel->currentTab()!=1 && panel->currentTab()!=6 && panel->currentTab()!=7)));
        }
    });
    output->setIconText(QStringLiteral("원문 보기"));
    toolbar->addAction(output);
    auto *slash=new QLabel(QStringLiteral(" / "),toolbar);slash->setAccessibleName(QStringLiteral("구분선"));toolbar->addWidget(slash);
    addCommonAction("OpenMechanismAnimation",QStringLiteral("애니메이션 제작"),33);
    auto *help=new QAction(QStringLiteral("도움말 / Help"),this);help->setObjectName("YoungcraftHelpAction");
    help->setShortcut(QKeySequence::HelpContents);help->setProperty("toolbarIconId",34);
    help->setToolTip(QStringLiteral("도움말 / Help (F1)"));
    connect(help,&QAction::triggered,this,&MainWindow::showHelp);toolbar->addAction(help);

    for (auto *action : toolbar->actions()) {
        if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(action))) {
            if (button->property("workflowSplit").toBool() || button->property("workflowLabeled").toBool()) continue;
            sizeSidebarButton(button);
            button->setAccessibleName(action->iconText());
            button->setObjectName(QStringLiteral("Toolbar%1Button").arg(action->objectName()));
        }
    }

    // Keep the original actions and shortcuts, changing only their toolbar
    // presentation. The panel menu exposes both dock toggles in one slot.
    auto *panels = addPopup(QStringLiteral("패널"), QStringLiteral("ToolbarPanels"), 25);
    panels->menu()->addAction(m_explorerDock->toggleViewAction());
    panels->menu()->addAction(m_structureDock->toggleViewAction());
    panels->menu()->addSeparator();
    panels->menu()->addAction(navigator);
    auto *themePicker = addPopup(QStringLiteral("테마"), QStringLiteral("ToolbarTheme"), 37);
    themePicker->setToolTip(QStringLiteral("테마 변경 · 팔레트, 사용자 지정, 문양"));
    detailMenu->addSeparator();
    detailMenu->addMenu(m_analysisMenu);
    openButton->defaultAction()->setIconText(QStringLiteral("열기"));
    drawing->setIconText(QStringLiteral("그리기"));
    findChild<QAction *>(QStringLiteral("MMOptimizationAction"))->setIconText(QStringLiteral("MM최적화"));
    findChild<QAction *>(QStringLiteral("CopyStructureImage"))->setIconText(QStringLiteral("그림복사"));
    saveImage->setIconText(QStringLiteral("그림저장"));
    orbitalMenu->menuAction()->setIconText(QStringLiteral("오비탈"));
    detail->setIconText(QStringLiteral("분석메뉴"));
    output->setIconText(QStringLiteral("원문"));
    findChild<QAction *>(QStringLiteral("ApplicationSettingsAction"))->setIconText(QStringLiteral("설정"));
    findChild<QAction *>(QStringLiteral("OpenMechanismAnimation"))->setIconText(QStringLiteral("애니메이션"));
    help->setIconText(QStringLiteral("도움말"));
    toolbar->setWorkflowLayout({
        findChild<QAction *>(QStringLiteral("NewStructure")), openButton->defaultAction(),
        projectAction, insertFragment, nullptr,
        drawing, findChild<QAction *>(QStringLiteral("MMOptimizationAction")),
        findChild<QAction *>(QStringLiteral("QMOptimizationAction")), nullptr,
        orbitalMenu->menuAction(), detail, nullptr,
        findChild<QAction *>(QStringLiteral("CopyStructureImage")), saveImage,
        findChild<QAction *>(QStringLiteral("OpenMechanismAnimation")), nullptr,
        panels, themePicker, output, findChild<QAction *>(QStringLiteral("ApplicationSettingsAction")), help
    });

    auto *displayPage = m_structureTabs->widget(0);
    auto *displayLayout = static_cast<QVBoxLayout *>(displayPage->layout());
    auto *displayScroll = new QScrollArea(displayPage);
    displayScroll->setObjectName("StructureDisplayScroll");
    displayScroll->setWidgetResizable(true);
    displayScroll->setFrameShape(QFrame::NoFrame);
    displayScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *displayContent = new QWidget;
    displayContent->setObjectName("StructureDisplayContent");
    auto *displaySections = new QVBoxLayout(displayContent);
    displaySections->setContentsMargins(0, 4, 0, 8);
    displaySections->setSpacing(16);
    displayScroll->setWidget(displayContent);
    displayLayout->addWidget(displayScroll);
    const auto addSection = [](QVBoxLayout *layout, const QString &title, const char *name) {
        auto *section = new QWidget;
        section->setObjectName("StructureToolSection");
        auto *rows = new QVBoxLayout(section);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(6);
        auto *heading = new QLabel(title, section);
        heading->setProperty("structureSectionTitle", true);
        rows->addWidget(heading);
        auto *tools = new SidebarFlowLayout;
        tools->setObjectName(QString::fromLatin1(name));
        tools->setSpacing(6);
        rows->addLayout(tools);
        layout->addWidget(section);
        return tools;
    };
    const auto structureButton = [addButton](QAction *action, QWidget *parent, const QString &label) {
        auto *button = addButton(action, parent);
        button->setProperty("sidebarButton", false);
        button->setProperty("structureTool", true);
        button->setObjectName(QStringLiteral("StructureTool_%1").arg(action->objectName()));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize(QSize(26, 26));
        button->setFixedSize(76, 62);
        auto font = button->font();
        font.setPixelSize(11);
        button->setFont(font);
        button->setText(label);
        button->setAccessibleName(sidebarButtonLabel(action->text()));
        button->setToolTip(action->toolTip().isEmpty() ? action->text() : action->toolTip());
        // Shared actions keep their menu labels; only this presentation is shortened.
        connect(action, &QAction::changed, button, [button, label] { button->setText(label); });
        return button;
    };
    auto *viewTools = addSection(displaySections, QStringLiteral("화면 정렬"), "StructureDisplayFlow");
    auto *atomTools = addSection(displaySections, QStringLiteral("원자 표시"), "StructureAtomFlow");
    auto *syncTools = addSection(displaySections, QStringLiteral("여러 뷰"), "StructureSyncFlow");
    displaySections->addStretch();
    const auto addDisplayButton = [&](SidebarFlowLayout *tools, QAction *action, int iconId, const QString &label) {
        action->setProperty("toolbarIconId", iconId);
        tools->addWidget(structureButton(action, displayContent, label));
    };
    addDisplayButton(viewTools, findChild<QAction *>("BestStructureView"), 31, QStringLiteral("자동 맞춤"));
    addDisplayButton(viewTools, findChild<QAction *>("CenterStructureView"), 8, QStringLiteral("중앙 정렬"));
    addDisplayButton(atomTools, findChild<QAction *>("HideCarbonHydrogens"), 6, QStringLiteral("C–H 숨김"));
    addDisplayButton(atomTools, findChild<QAction *>("RestoreCarbonHydrogens"), 7, QStringLiteral("C–H 복원"));
    addDisplayButton(atomTools, m_atomLabelsMenu->menuAction(), 20, QStringLiteral("원자 라벨"));
    addDisplayButton(atomTools, m_atomFocusMenu->menuAction(), 17, QStringLiteral("원자 강조"));
    addDisplayButton(syncTools, m_syncViewsAction, 10, QStringLiteral("뷰 동기화"));

    if(auto *ligands=m_drawBar->findChild<QPushButton *>("LabLigandsButton"))
        ligands->setIcon(uiIcon(UiIcon::Library, ligands));
    auto *tabs = m_structureTabs->tabBar();
    tabs->setExpanding(false);
    for (int tab = 0; tab < tabs->count(); ++tab) {
        const auto label = tabs->tabText(tab);
        tabs->setTabToolTip(tab, label);
        tabs->setAccessibleTabName(tab, label);
    }

    auto *editPage = qobject_cast<QScrollArea *>(m_structureTabs->widget(1))->widget();
    auto *editLayout = static_cast<QVBoxLayout *>(editPage->layout());
    auto *editButtons = new SidebarFlowLayout;
    editButtons->setObjectName("StructureEditFlow");
    editButtons->setSpacing(6);
    editLayout->insertLayout(0, editButtons);
    const auto addEditButton = [&](QAction *action, int iconId) {
        action->setProperty("toolbarIconId", iconId);
        const auto name = action->objectName();
        const auto label = name == "DrawCurrentStructure" ? QStringLiteral("구조 편집")
            : name == "GeometryDragTool0" ? QStringLiteral("원자 이동")
            : name == "FreezeOptimizationCore" ? QStringLiteral("구조 고정")
            : action->menu() == m_viewportEditMenu ? QStringLiteral("정밀 편집")
            : QStringLiteral("fragment");
        editButtons->addWidget(structureButton(action, editPage, label));
    };
    auto *draw = new QAction(QStringLiteral("현재 구조 편집"), editPage);
    draw->setObjectName(QStringLiteral("DrawCurrentStructure"));
    connect(draw, &QAction::triggered, this, [this] {
        if (!m_currentFile.isEmpty()) newDrawingDocument(m_view->molecule());
        else setDrawingMode(!m_drawingMode);
    });
    addEditButton(draw, 2);

    m_viewportEditMenu = new QMenu(QStringLiteral("정밀 편집"), editPage);
    auto *editTools = new QActionGroup(m_viewportEditMenu);
    editTools->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    const QStringList editNames = {QStringLiteral("원자 이동"), QStringLiteral("fragment 각도"),
        QStringLiteral("fragment 비틀림"), QStringLiteral("molecule 이동"), QStringLiteral("molecule 회전")};
    const QStringList editHints = {QStringLiteral("선택 원자를 왼쪽 버튼으로 드래그 · Ctrl+D"),
        QStringLiteral("가지 원자를 드래그하여 각도 조정"), QStringLiteral("가지 원자를 드래그하여 결합축 회전"),
        QStringLiteral("molecule를 왼쪽 버튼으로 드래그하여 이동"), QStringLiteral("molecule를 왼쪽 버튼으로 드래그하여 회전")};
    m_viewportEditMenu->setToolTipsVisible(true);
    for (int mode = 0; mode < editNames.size(); ++mode) {
        auto *action = m_viewportEditMenu->addAction(editNames[mode]);
        action->setObjectName(QStringLiteral("GeometryDragTool%1").arg(mode));
        action->setToolTip(editHints[mode]);
        action->setCheckable(true);
        if (mode == 0) addEditButton(action, 27);
        editTools->addAction(action);
        connect(action, &QAction::triggered, this, [this, mode, hint = editHints[mode]](bool on) {
            setAtomDragMode(on);
            if (!on) return;
            m_view->setTransformMode(mode);
            m_workspace->setCurrentWidget(m_moleculeWorkspace);
            updatePanelActions();
            setStatus(hint, 0);
        });
    }
    auto *centricTool = m_viewportEditMenu->addAction(QStringLiteral("결합 중심 편집"));
    centricTool->setObjectName(QStringLiteral("BondCentricTool"));
    centricTool->setCheckable(true);
    centricTool->setToolTip(QStringLiteral("결합 끝점 드래그: 각도 · Ctrl: 비틀림 · 오른쪽: 거리 · Alt: 반대쪽"));
    editTools->addAction(centricTool);
    connect(centricTool, &QAction::triggered, this, [this, centricTool](bool on) {
        if (on) {
            ensureEditableDocument();
            setDrawingMode(false);
            setAtomDragMode(false);
            m_workspace->setCurrentWidget(m_moleculeWorkspace);
            setStatus(centricTool->toolTip(), 0);
        }
        m_view->setBondCentricMode(on);
        updatePanelActions();
    });
    m_viewportEditMenu->addSeparator();
    auto *freezeCore = m_viewportEditMenu->addAction(QStringLiteral("구조 고정"), this, [this] {
        auto edited = m_view->molecule();
        const auto ids = m_view->selection().atoms;
        for (int i = 0; i < edited.atoms.size(); ++i)
            if (ids.isEmpty() || ids.contains(i)) edited.atoms[i].optimizationFixed = true;
        commitEditedMolecule(edited, false);
        setStatus(QStringLiteral("원자 %1개 고정 · 추가 원자는 MM / xTB에서 자유 최적화됩니다.")
            .arg(ids.isEmpty() ? edited.atoms.size() : ids.size()), 8000);
    });
    freezeCore->setObjectName(QStringLiteral("FreezeOptimizationCore"));
    addEditButton(freezeCore, 28);
    freezeCore->setToolTip(QStringLiteral("선택 원자를 고정합니다. 선택이 없으면 현재 구조 전체를 고정합니다."));
    m_viewportEditMenu->addAction(QStringLiteral("고정 해제"), this, [this] {
        auto edited = m_view->molecule();
        const auto ids = m_view->selection().atoms;
        for (int i = 0; i < edited.atoms.size(); ++i)
            if (ids.isEmpty() || ids.contains(i)) edited.atoms[i].optimizationFixed = false;
        commitEditedMolecule(edited, false);
        setStatus(QStringLiteral("최적화 고정을 해제했습니다."));
    })->setObjectName(QStringLiteral("UnfreezeOptimizationCore"));
    m_viewportEditMenu->addSeparator();
    m_viewportEditMenu->addAction(QStringLiteral("편집 도구 종료"), this, [this] {
        m_view->setBondCentricMode(false);
        if (m_dragAtoms) setAtomDragMode(false);
        if (m_drawingMode) setDrawingMode(false);
        updatePanelActions();
    });

    addEditButton(m_viewportEditMenu->menuAction(), 29);
    m_viewportEditMenu->addSeparator();
    m_viewportEditMenu->addAction(m_geometryAction);
    auto *insertMenu = new QMenu(QStringLiteral("fragments / ligands"), editPage);
    insertMenu->addActions(libraryMenu->actions());
    addEditButton(insertMenu->menuAction(), 30);

    const auto setOperationIcon = [this](const QString &name, UiIcon icon) {
        if (auto *action = findChild<QAction *>(name))
            action->setProperty("operationIcon", static_cast<int>(icon));
    };
    setOperationIcon(QStringLiteral("MMOptimizationAction"), UiIcon::Optimize);
    setOperationIcon(QStringLiteral("QMOptimizationAction"), UiIcon::Calculate);
    setOperationIcon(QStringLiteral("CopyStructureImage"), UiIcon::ImageCopy);
    setOperationIcon(QStringLiteral("SaveImageDirect"), UiIcon::ImageSave);
    setOperationIcon(QStringLiteral("ToolbarExport"), UiIcon::Export);
    setOperationIcon(QStringLiteral("SaveXYZDirect"), UiIcon::Save);
    setOperationIcon(QStringLiteral("InsertFragmentAction"), UiIcon::InsertFragment);
    setOperationIcon(QStringLiteral("OpenLabLigandsAction"), UiIcon::Library);
    setOperationIcon(QStringLiteral("BuildLabComplexAction"), UiIcon::InsertFragment);
    setOperationIcon(QStringLiteral("ApplicationSettingsAction"), UiIcon::Style);
    setOperationIcon(QStringLiteral("DrawCurrentStructure"), UiIcon::EditAtoms);
    setOperationIcon(QStringLiteral("ToggleDrawingTools"), UiIcon::EditAtoms);
    setOperationIcon(QStringLiteral("FreezeOptimizationCore"), UiIcon::Lock);
    setOperationIcon(QStringLiteral("UnfreezeOptimizationCore"), UiIcon::Lock);
    const QVector<UiIcon> analysisIcons{UiIcon::Geometry, UiIcon::Frequency, UiIcon::Scan,
        UiIcon::Irc, UiIcon::Spectrum};
    for (int i = 0; i < analysisIcons.size(); ++i)
        setOperationIcon(QStringLiteral("AnalysisPanelTab%1").arg(i), analysisIcons[i]);
    setOperationIcon(QStringLiteral("AnalysisPanelTab6"), UiIcon::Orbital);

    struct Theme { QString name, description, paper, surface, tint, ink, border; };
    const QVector<Theme> themes = {
        {QStringLiteral("구름 소다"), QStringLiteral("맑은 소다빛 종이 · 차분한 블루 잉크"), "#edf4fa", "#fbfdff", "#c5dfee", "#446781", "#c2d3df"},
        {QStringLiteral("세이지 온실"), QStringLiteral("세이지 · 아이보리 · 식물 표본실"), "#eef4ee", "#fcfdf8", "#cbdcc6", "#4d6c5b", "#c6d4c6"},
        {QStringLiteral("라일락 노트"), QStringLiteral("보랏빛 안개 · 따뜻한 노트 종이"), "#f2eef8", "#fefcff", "#dbceec", "#6d5b85", "#d4c9e1"},
        {QStringLiteral("오트밀 아틀리에"), QStringLiteral("오트밀 종이 · 부드러운 모카 잉크"), "#f6f1e7", "#fffdf7", "#e6d8bb", "#79634c", "#ded1bc"},
        {QStringLiteral("로즈 밀크"), QStringLiteral("빛바랜 장미 · 우윳빛 도자기"), "#f8eef0", "#fffcfc", "#edced7", "#865e6d", "#e4cbd3"},
        {QStringLiteral("살구 다실"), QStringLiteral("살구빛 햇살 · 크림색 찻잔"), "#faf0e8", "#fffdf9", "#f0d2b8", "#865f49", "#e5cfbd"},
        {QStringLiteral("교수님이 보고있어"), QStringLiteral("교수님 사진 배경 · 불투명도 60% · 차분한 블루 그레이"), "#edf1f5", "#fbfcfe", "#ced9e3", "#4c6278", "#c7d1dc"},
        {QStringLiteral("Black"), QStringLiteral("검정"), "#101010", "#1e1e1e", "#303030", "#484848", "#383838"},
        {QStringLiteral("Dark"), QStringLiteral("어두운 회색"), "#181818", "#222222", "#323232", "#484848", "#383838"},
        {QStringLiteral("Gray"), QStringLiteral("회색"), "#303030", "#393939", "#454545", "#555555", "#555555"},
        {QStringLiteral("Light"), QStringLiteral("밝은 회색"), "#f2f2f2", "#ffffff", "#e5e5e5", "#555555", "#cccccc"},
        {QStringLiteral("사용자 테마"), QStringLiteral("사용자 지정 색상"), "#181818", "#222222", "#323232", "#484848", "#383838"}
    };
    auto *themeMenu = viewMenu->addMenu(QStringLiteral("테마"));
    auto *paletteMenu = themeMenu->addMenu(QStringLiteral("팔레트"));
    paletteMenu->setObjectName(QStringLiteral("AppThemeSelector"));
    paletteMenu->setToolTipsVisible(true);
    auto *themeGroup = new QActionGroup(paletteMenu);
    for (int i = 0; i < themes.size(); ++i) {
        const auto &theme = themes[i];
        auto *action = paletteMenu->addAction(theme.name);
        action->setObjectName(QStringLiteral("PastelTheme%1").arg(i));
        action->setToolTip(theme.description);
        action->setCheckable(true);
        QPixmap chip(24, 24);
        chip.fill(Qt::transparent);
        QPainter painter(&chip);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(theme.border));
        painter.setBrush(QColor(theme.tint));
        painter.drawEllipse(QRectF(2, 2, 20, 20));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(theme.surface));
        painter.drawEllipse(QRectF(6, 6, 8, 8));
        painter.setBrush(QColor(theme.ink));
        painter.drawEllipse(QRectF(15, 14, 5, 5));
        painter.end();
        action->setIcon(QIcon(chip));
        action->setData(i);
        themeGroup->addAction(action);
    }
    auto applyTheme = [this,toolbar,themes,themeGroup](int index) {
        index = qBound(0, index, int(themes.size())-1);
        auto t=themes[index];
        if(index==11) {
            QString *fields[]={&t.paper,&t.surface,&t.tint,&t.ink,&t.border};
            const char *keys[]={"paper","surface","tint","ink","border"};
            for(int i=0;i<5;++i) {
                const QColor saved(QSettings().value(QStringLiteral("ui/customTheme/")+keys[i],*fields[i]).toString());
                if(saved.isValid())*fields[i]=saved.name();
            }
        }
        setProperty("professorBackdrop", index == 6);
        auto *glowTimer=findChild<QTimer*>(QStringLiteral("ProfessorGlowTimer"));
        if(!glowTimer) {
            glowTimer=new QTimer(this);glowTimer->setObjectName(QStringLiteral("ProfessorGlowTimer"));
            glowTimer->setInterval(40);
            connect(glowTimer,&QTimer::timeout,this,[this]{
                if(isMinimized())return;
                for(auto *view:findChildren<MoleculeView*>())if(view->isVisible())view->update();
            });
        }
        if(index==6)glowTimer->start();else glowTimer->stop();
        const bool dark = QColor(t.paper).lightness()<128;
        const QColor customText(QSettings().value(QStringLiteral("ui/customTheme/text"),dark ? "#e8e8e8" : "#34404b").toString());
        const QString text=index==11 && customText.isValid() ? customText.name() : dark ? QStringLiteral("#e8e8e8") : QStringLiteral("#34404b"),field=t.surface;
        const QString border=index >= 7 ? t.border : QColor(t.ink).lighter(150).name();
        setProperty("appPattern",QColor(t.paper).lightness()<128 ? -1 : QSettings().value(QStringLiteral("ui/patternTemplate"),-1).toInt());
        setProperty("appPatternPaper",QColor(t.paper));
        setProperty("appPatternInk",QColor(t.ink));

        QPalette colors=palette();
        colors.setColor(QPalette::Window,QColor(t.paper));
        colors.setColor(QPalette::WindowText,QColor(text));
        colors.setColor(QPalette::Text,QColor(text));
        colors.setColor(QPalette::ButtonText,QColor(text));
        colors.setColor(QPalette::Base,QColor(field));
        colors.setColor(QPalette::Button,QColor(field));
        colors.setColor(QPalette::AlternateBase,QColor(t.paper));
        colors.setColor(QPalette::Highlight,QColor(t.ink));
        colors.setColor(QPalette::HighlightedText,Qt::white);
        colors.setColor(QPalette::ToolTipBase,QColor(field));
        colors.setColor(QPalette::ToolTipText,QColor(text));
        colors.setColor(QPalette::Disabled,QPalette::Text,QColor(dark ? "#ababab" : "#656565"));
        colors.setColor(QPalette::Disabled,QPalette::WindowText,QColor(dark ? "#ababab" : "#656565"));
        colors.setColor(QPalette::Disabled,QPalette::ButtonText,QColor(dark ? "#ababab" : "#656565"));
        QApplication::setPalette(colors);
        setPalette(colors);
        setStyleSheet(QStringLiteral(
            "QMainWindow,QDockWidget,QToolBar,QStatusBar { background:%1; color:%2; }"
            "QScrollArea,QScrollArea > QWidget,QScrollArea > QWidget > QWidget,QWidget#MMOptimizationPanel,"
            "QStackedWidget,QStackedWidget > .QWidget,QDockWidget > .QWidget,QToolBox::page {background:%1;color:%2;}"
            "QLabel,QCheckBox,QRadioButton,QGroupBox { color:%2; }"
            "QToolBar { border:0; spacing:4px; padding:4px; }"
            "QDockWidget { border:0; }"
            "QDockWidget::title { background:%7; color:%2; padding:1px 8px; text-align:left; }"
            "QDockWidget::close-button { subcontrol-position:top right; width:20px; height:20px; }"
            "QDockWidget::close-button:hover { background:%4; border:1px solid %3; }"
            "QMainWindow::separator { background:%6; width:4px; height:4px; }"
            "QMainWindow::separator:hover { background:%3; }"
            "QDockWidget QStackedWidget,QDockWidget QScrollArea,QDockWidget QTabWidget::pane { background:%1; border:0; }"
            "QWidget#StructureToolsContainer,QWidget#StructureDisplayPage,QWidget#StructureDisplayContent,QWidget#StructureToolSection,QWidget#StructureEditPage,QDockWidget QScrollArea > QWidget { background:%1; }"
            "QDockWidget QAbstractItemView { border:1px solid %6; border-radius:2px; }"
            "QHeaderView::section { background:%7; color:%2; border:0; padding:4px; }"
            "QToolButton,QPushButton,QComboBox { padding:4px; border:1px solid %6; border-radius:2px; background:%4; color:%2; }"
            "QToolButton:checked,QPushButton:checked,QTabBar::tab:selected { background:%3; color:%5; }"
            "QToolButton:hover,QPushButton:hover { border:1px solid %3; background:%7; }"
            "QToolButton:checked:hover,QPushButton:checked:hover { background:%3; }"
            "QToolButton:disabled,QPushButton:disabled,QToolButton:disabled:checked,QPushButton:disabled:checked { color:#68717b; background:%1; border-color:%6; }"
            "QToolButton[sidebarButton=true],QPushButton[sidebarButton=true] { padding:0; border-radius:7px; }"
            "QToolButton:checked,QPushButton:checked { border-color:%3; }"
            "QWidget#StructureEditPage QPushButton:checked {background:%3;color:white;border:2px solid #61baff;padding:0;}"
            "QPushButton#Document_deleteAtom {border:1px solid #cd6868;}"
            "QPushButton#Document_deleteAtom:hover {background:#993838;color:white;}"
            "QToolButton[sidebarButton=true]::menu-indicator { image:none; width:0; }"
            "QToolButton[sidebarButton=true]:focus,QPushButton[sidebarButton=true]:focus { border:1px solid %3; }"
            "QToolButton[structureTool=true] { padding:3px 0; border:1px solid transparent; border-radius:8px; background:transparent; color:%2; }"
            "QToolButton[structureTool=true]:hover { background:%7; border-color:%6; }"
            "QToolButton[structureTool=true]:checked,QToolButton[structureTool=true]:checked:hover { background:%3; color:%5; border-color:%3; }"
            "QToolButton[structureTool=true]:disabled { background:transparent; color:#87929c; border-color:transparent; }"
            "QToolButton[structureTool=true]:focus { border-color:%3; }"
            "QToolButton[structureTool=true]::menu-indicator { subcontrol-position:top right; top:6px; right:6px; width:7px; height:7px; }"
            "QLabel[structureSectionTitle=true] { font-size:11px; font-weight:600; color:%2; padding:0 2px; }"
            "QToolBar#MainToolBar { border:0; border-bottom:1px solid %6; spacing:0; padding:3px 8px; }"
            "QToolBar#MainToolBar::separator { background:%6; width:1px; margin:10px 7px; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true] { padding:0; border:1px solid transparent; border-radius:8px; background:transparent; color:%2; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]:hover { background:%7; border-color:transparent; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]:checked,QToolBar#MainToolBar QToolButton[workflowTool=true]:checked:hover { background:%3; color:%5; border-color:%3; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]:disabled { background:transparent; color:#87929c; border-color:transparent; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]:focus { border-color:%3; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]::menu-button { width:14px; border:0; border-left:1px solid transparent; border-radius:0; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]::menu-button:hover { background:%7; border-left:1px solid %6; }"
            "QToolBar#MainToolBar QToolButton[workflowTool=true]::menu-indicator { image:none; width:0; }"
            "QToolButton[analysisNavigation=true] { background:transparent; border:1px solid transparent; border-radius:8px; }"
            "QToolButton[analysisNavigation=true]:hover { background:%7; border-color:transparent; }"
            "QToolButton[analysisNavigation=true]:checked,QToolButton[analysisNavigation=true]:checked:hover { background:%3; color:%5; border-color:%3; }"
            "QToolButton[analysisNavigation=true]:focus { border-color:%3; }"
            "QTabWidget::pane { border:1px solid %6; background:%1; }"
            "QTabWidget#DocumentTabs::pane { border:0; }"
            "QTabBar::tab { padding:6px 12px; color:%2; background:%4; border:1px solid %6; }"
            "QTabBar::tab:hover { background:%7; }"
            "QTabBar::tab:selected { background:%3; color:%5; border-color:%3; }"
            "QTabWidget#StructureToolsTabs QTabBar::tab { min-width:54px; height:30px; padding:0 6px;"
            " margin-right:4px; border:1px solid %6; border-radius:7px; background:%4; }"
            "QTabWidget#StructureToolsTabs QTabBar::tab:hover { border-color:%3; background:%7; }"
            "QTabWidget#StructureToolsTabs QTabBar::tab:selected { border-color:%3; background:%3; }"
            "QAbstractItemView,QPlainTextEdit,QTextEdit,QLineEdit,QSpinBox,QDoubleSpinBox { background:%4; color:%2; selection-background-color:%3; selection-color:white; }"
            "QMenuBar,QMenu { background:%1; color:%2; } QMenu::item:selected { background:%3; color:%5; }"
            "QWidget#MoleculeViewport { background:%1; }"
            "QToolTip { background:%4; color:%2; border:1px solid %6; padding:5px; }"
        ).arg(t.paper,text,t.ink,field,QStringLiteral("#ffffff"),border,t.tint));
        const int density=qBound(0,QSettings().value(QStringLiteral("ui/density"),1).toInt(),2);
        setStyleSheet(styleSheet()+QStringLiteral(
            "QToolButton,QPushButton,QComboBox,QTabBar::tab {border-radius:2px;}"
            "QToolButton[sidebarButton=true],QPushButton[sidebarButton=true],QToolButton[structureTool=true],"
            "QToolBar#MainToolBar QToolButton[workflowTool=true],QToolButton[analysisNavigation=true],"
            "QTabWidget#StructureToolsTabs QTabBar::tab {border-radius:2px;}"
            "QLineEdit,QSpinBox,QDoubleSpinBox {border:1px solid %1;border-radius:2px;padding:%2px;}"
            "QPushButton:focus,QToolButton:focus,QLineEdit:focus,QComboBox:focus {border:1px solid %3;}"
            "QPushButton:pressed,QToolButton:pressed {background:%4;}"
            "QDialog {background:%5;color:%6;}"
            "QDialog QTabWidget QStackedWidget > QWidget,QDialog QScrollArea > QWidget > QWidget {background:%5;color:%6;}"
            "QDialog QTabWidget QLabel {color:%6;background:transparent;}"
            "QPushButton:disabled,QLabel:disabled,QCheckBox:disabled,QRadioButton:disabled,QToolButton:disabled {color:%3;}"
            "QDialog QSlider::groove:horizontal {height:4px;background:%1;}"
            "QDialog QSlider::handle:horizontal {width:12px;margin:-4px 0;border-radius:6px;background:%3;}"
            "QDialog QSpinBox::up-button,QDialog QDoubleSpinBox::up-button,QDialog QSpinBox::down-button,QDialog QDoubleSpinBox::down-button {width:16px;}"
        ).arg(border).arg(2+density).arg(dark ? "#b8b8b8" : "#555555",t.ink,t.paper,text));
        QString family=QSettings().value("ui/fontFamily",QApplication::font().family()).toString();
        family.replace("\\","\\\\");family.replace("'","\\'");
        const int points=qBound(7,QSettings().value("ui/fontSize",QApplication::font().pointSize()).toInt(),20);
        setStyleSheet(styleSheet()+QStringLiteral(
            "QAbstractButton,QLabel,QLineEdit,QComboBox,QAbstractSpinBox,QAbstractItemView,QHeaderView,QMenu,QMenuBar,QTabBar,QGroupBox,QStatusBar {font-family:'%1';font-size:%2pt;}"
        ).arg(family).arg(points));
        for (auto *action : findChildren<QAction *>()) {
            if(index>=7&&!action->icon().isNull())continue;
            const auto operation = action->property("operationIcon");
            if (operation.isValid()) {
                action->setIcon(uiIcon(static_cast<UiIcon>(operation.toInt()), this));
                continue;
            }
            const auto iconId = action->property("toolbarIconId");
            if (iconId.isValid()) action->setIcon(actionIcon(iconId.toInt(), QColor(index>=7 ? "#446781" : t.ink)));
        }
        // Custom split widgets have their own toolbar actions. Keep their overflow
        // and accessibility metadata aligned with the visible default operation.
        for (auto *action : toolbar->actions()) {
            auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(action));
            if (!button || !button->property("workflowSplit").toBool()) continue;
            action->setIcon(button->icon());
            action->setText(button->accessibleName());
            action->setToolTip(button->toolTip());
        }
        if (index < 7) for (int tab = 0; tab < m_structureTabs->count(); ++tab)
            m_structureTabs->setTabIcon(tab, actionIcon(tab == 0 ? 9 : tab == 1 ? 2 : 3, QColor(t.ink)));
        themeGroup->actions().at(index)->setChecked(true);
        for(auto *view:findChildren<MoleculeView *>())view->update();
        for(auto *surface:findChildren<QWidget *>(QStringLiteral("MoleculeViewport")))surface->update();
        QSettings().setValue(QStringLiteral("ui/theme"), index);
        uiPattern::synchronizeDialogs(this);
        for(auto *button:toolbar->findChildren<QToolButton*>()) {
            if(!button->property("workflowTool").toBool())continue;
            button->ensurePolished();const QFontMetrics metrics(button->font());
            button->setFixedSize(qMax(54,metrics.horizontalAdvance(button->text())+24),qMax(52,metrics.height()+34));
        }
        toolbar->setFixedHeight(qMax(60,QFontMetrics(toolbar->font()).height()+46));
    };
    connect(themeGroup, &QActionGroup::triggered, this, [applyTheme](QAction *action) {
        applyTheme(action->data().toInt());
    });
    auto *customizeTheme = themeMenu->addAction(QStringLiteral("테마 사용자 지정..."),this,[this,applyTheme,themes] {
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("테마 사용자 지정"));
        dialog.setObjectName(QStringLiteral("CustomThemeEditor"));
        auto *layout=new QVBoxLayout(&dialog);
        auto *form=new QFormLayout;
        layout->addLayout(form);
        QStringList keys{"paper","surface","tint","ink","border","text"};
        QStringList labels{QStringLiteral("창 배경"),QStringLiteral("컨트롤 배경"),QStringLiteral("마우스 오버"),QStringLiteral("선택 배경"),QStringLiteral("구분선"),QStringLiteral("글자")};
        int previous=qBound(0,QSettings().value("ui/theme",8).toInt(),int(themes.size())-1);
        const auto base=themes[previous];
        QStringList defaults{base.paper,base.surface,base.tint,base.ink,base.border,QColor(base.paper).lightness()<128 ? "#e8e8e8" : "#34404b"};
        QVariantList saved;
        QList<QLineEdit*> edits;
        for(int i=0;i<keys.size();++i) {
            const auto key=QStringLiteral("ui/customTheme/")+keys[i];
            saved<<QSettings().value(key);
            auto *row=new QWidget(&dialog);auto *rowLayout=new QHBoxLayout(row);rowLayout->setContentsMargins(0,0,0,0);
            auto *edit=new QLineEdit(QSettings().value(key,defaults[i]).toString(),row);
            edit->setMaxLength(7);edits<<edit;rowLayout->addWidget(edit);
            auto *choose=new QPushButton(QStringLiteral("色"),row);rowLayout->addWidget(choose);
            connect(choose,&QPushButton::clicked,&dialog,[edit,&dialog]{const auto color=QColorDialog::getColor(QColor(edit->text()),&dialog);if(color.isValid()){edit->setText(color.name());emit edit->editingFinished();}});
            form->addRow(labels[i],row);
        }
        auto *density=new QComboBox(&dialog);
        density->addItems({QStringLiteral("Compact"),QStringLiteral("Normal"),QStringLiteral("Spacious")});
        int savedDensity=qBound(0,QSettings().value("ui/density",1).toInt(),2);
        density->setCurrentIndex(savedDensity);form->addRow(QStringLiteral("화면 밀도"),density);
        auto *fontFamily=new QFontComboBox(&dialog);fontFamily->setObjectName("ThemeFontFamily");
        QVariant savedFamily=QSettings().value("ui/fontFamily"),savedSize=QSettings().value("ui/fontSize");
        fontFamily->setCurrentFont(QFont(savedFamily.isValid()?savedFamily.toString():QApplication::font().family()));
        form->addRow(QStringLiteral("UI 글꼴"),fontFamily);
        auto *fontSize=new QSpinBox(&dialog);fontSize->setObjectName("ThemeFontSize");fontSize->setRange(7,20);fontSize->setSuffix(" pt");
        fontSize->setValue(savedSize.isValid()?savedSize.toInt():QApplication::font().pointSize());form->addRow(QStringLiteral("글꼴 크기"),fontSize);
        auto preview=[=] {
            for(auto *edit:edits)if(!QColor(edit->text()).isValid())return;
            for(int i=0;i<keys.size();++i)QSettings().setValue(QStringLiteral("ui/customTheme/")+keys[i],QColor(edits[i]->text()).name());
            QSettings().setValue(QStringLiteral("ui/density"),density->currentIndex());
            QSettings().setValue("ui/fontFamily",fontFamily->currentFont().family());
            QSettings().setValue("ui/fontSize",fontSize->value());
            applyTheme(11);
        };
        connect(density,&QComboBox::currentIndexChanged,&dialog,preview);
        connect(fontFamily,&QFontComboBox::currentFontChanged,&dialog,preview);
        connect(fontSize,&QSpinBox::valueChanged,&dialog,preview);
        for(auto *edit:edits)connect(edit,&QLineEdit::editingFinished,&dialog,preview);
        auto *named=new QComboBox(&dialog);named->setObjectName("SavedUserThemes");
        auto refreshNames=[=]{named->clear();named->addItems(QSettings().value("ui/namedThemes").toMap().keys());};refreshNames();
        form->addRow(QStringLiteral("저장한 테마"),named);
        auto *management=new QHBoxLayout;layout->addLayout(management);
        auto addManagement=[&](const QString &label,const char *id){auto *button=new QPushButton(label,&dialog);button->setObjectName(id);management->addWidget(button);return button;};
        auto snapshot=[=]{QVariantMap values;for(int i=0;i<keys.size();++i)values.insert(keys[i],edits[i]->text());values.insert("density",density->currentIndex());values.insert("fontFamily",fontFamily->currentFont().family());values.insert("fontSize",fontSize->value());return values;};
        connect(addManagement(QStringLiteral("다른 이름으로 저장"),"SaveNamedTheme"),&QPushButton::clicked,&dialog,[&,snapshot,refreshNames]{
            for(auto *edit:edits)if(!QColor(edit->text()).isValid()){edit->setFocus();return;}
            bool ok=false;const auto name=QInputDialog::getText(&dialog,QStringLiteral("테마 저장"),QStringLiteral("이름"),QLineEdit::Normal,{},&ok).trimmed();if(!ok||name.isEmpty()||name.size()>80)return;
            auto themes=QSettings().value("ui/namedThemes").toMap();if(themes.contains(name)&&QMessageBox::question(&dialog,QStringLiteral("테마 저장"),QStringLiteral("같은 이름의 테마를 덮어쓸까요?"))!=QMessageBox::Yes)return;
            themes.insert(name,snapshot());QSettings().setValue("ui/namedThemes",themes);refreshNames();named->setCurrentText(name);
        });
        connect(addManagement(QStringLiteral("불러오기"),"LoadNamedTheme"),&QPushButton::clicked,&dialog,[=]{
            const auto values=QSettings().value("ui/namedThemes").toMap().value(named->currentText()).toMap();if(values.isEmpty())return;
            for(const auto &key:keys)if(!QColor(values.value(key).toString()).isValid())return;
            for(int i=0;i<keys.size();++i)edits[i]->setText(values.value(keys[i]).toString());
            density->setCurrentIndex(qBound(0,values.value("density",1).toInt(),2));fontFamily->setCurrentFont(QFont(values.value("fontFamily",QApplication::font().family()).toString()));fontSize->setValue(values.value("fontSize",QApplication::font().pointSize()).toInt());preview();
        });
        connect(addManagement(QStringLiteral("이름 변경"),"RenameNamedTheme"),&QPushButton::clicked,&dialog,[&,refreshNames]{
            const auto old=named->currentText();if(old.isEmpty())return;bool ok=false;
            const auto name=QInputDialog::getText(&dialog,QStringLiteral("테마 이름 변경"),QStringLiteral("이름"),QLineEdit::Normal,old,&ok).trimmed();if(!ok||name.isEmpty()||name.size()>80||name==old)return;
            auto themes=QSettings().value("ui/namedThemes").toMap();if(themes.contains(name)&&QMessageBox::question(&dialog,QStringLiteral("테마 이름 변경"),QStringLiteral("같은 이름의 테마를 덮어쓸까요?"))!=QMessageBox::Yes)return;
            const auto values=themes.take(old);themes.insert(name,values);QSettings().setValue("ui/namedThemes",themes);refreshNames();named->setCurrentText(name);
        });
        connect(addManagement(QStringLiteral("삭제"),"DeleteNamedTheme"),&QPushButton::clicked,&dialog,[&,refreshNames]{
            const auto name=named->currentText();if(name.isEmpty()||QMessageBox::question(&dialog,QStringLiteral("테마 삭제"),QStringLiteral("선택한 테마를 삭제할까요?"))!=QMessageBox::Yes)return;
            auto themes=QSettings().value("ui/namedThemes").toMap();themes.remove(name);QSettings().setValue("ui/namedThemes",themes);refreshNames();
        });
        auto *transfer=new QHBoxLayout;layout->addLayout(transfer);
        auto *importTheme=new QPushButton(QStringLiteral("가져오기"),&dialog);transfer->addWidget(importTheme);
        auto *exportTheme=new QPushButton(QStringLiteral("내보내기"),&dialog);transfer->addWidget(exportTheme);
        connect(exportTheme,&QPushButton::clicked,&dialog,[&dialog,keys,edits,density,fontFamily,fontSize]{
            for(auto *edit:edits)if(!QColor(edit->text()).isValid())return;
            const auto path=QFileDialog::getSaveFileName(&dialog,QStringLiteral("테마 내보내기"),{},QStringLiteral("JSON (*.json)"));if(path.isEmpty())return;
            QJsonObject values;for(int i=0;i<keys.size();++i)values.insert(keys[i],QColor(edits[i]->text()).name());
            values.insert("schema",1);values.insert("density",density->currentIndex());
            values.insert("fontFamily",fontFamily->currentFont().family());values.insert("fontSize",fontSize->value());
            QFile file(path);if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(values).toJson());
        });
        connect(importTheme,&QPushButton::clicked,&dialog,[&dialog,keys,edits,density,fontFamily,fontSize,preview]{
            const auto path=QFileDialog::getOpenFileName(&dialog,QStringLiteral("테마 가져오기"),{},QStringLiteral("JSON (*.json)"));if(path.isEmpty())return;
            QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>65536)return;
            QJsonParseError error;const auto document=QJsonDocument::fromJson(file.readAll(),&error);
            if(error.error!=QJsonParseError::NoError||!document.isObject())return;
            const auto values=document.object();if(values.value("schema").toInt()!=1)return;
            for(const auto &key:values.keys())if(key!="schema"&&key!="density"&&key!="fontFamily"&&key!="fontSize"&&!keys.contains(key))return;
            if(values.contains("fontFamily")&&(!values.value("fontFamily").isString()||values.value("fontFamily").toString().size()>200))return;
            if(values.contains("fontSize")&&(!values.value("fontSize").isDouble()||values.value("fontSize").toDouble()!=values.value("fontSize").toInt()||values.value("fontSize").toInt()<7||values.value("fontSize").toInt()>20))return;
            for(const auto &key:keys)if(!values.value(key).isString()||!QColor(values.value(key).toString()).isValid())return;
            const auto level=values.value("density");if(!level.isDouble()||level.toDouble()!=level.toInt(-1)||level.toInt()<0||level.toInt()>2)return;
            for(int i=0;i<keys.size();++i)edits[i]->setText(values.value(keys[i]).toString());
            if(values.contains("fontFamily"))fontFamily->setCurrentFont(QFont(values.value("fontFamily").toString()));
            if(values.contains("fontSize"))fontSize->setValue(values.value("fontSize").toInt());
            density->setCurrentIndex(level.toInt());preview();
        });
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::Apply|QDialogButtonBox::RestoreDefaults,&dialog);layout->addWidget(buttons);
        connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dialog,[&,preview]{
            for(auto *edit:edits)if(!QColor(edit->text()).isValid()){edit->setFocus();return;}
            preview();saved.clear();for(const auto &key:keys)saved<<QSettings().value(QStringLiteral("ui/customTheme/")+key);previous=11;savedDensity=density->currentIndex();savedFamily=QSettings().value("ui/fontFamily");savedSize=QSettings().value("ui/fontSize");
        });
        connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QPushButton::clicked,&dialog,[=]{
            const QStringList reset{"#181818","#222222","#323232","#484848","#383838","#e8e8e8"};
            for(int i=0;i<edits.size();++i)edits[i]->setText(reset[i]);density->setCurrentIndex(1);fontFamily->setCurrentFont(QApplication::font());fontSize->setValue(QApplication::font().pointSize());preview();
        });
        connect(buttons,&QDialogButtonBox::accepted,&dialog,[&dialog,edits,preview]{for(auto *edit:edits)if(!QColor(edit->text()).isValid()){edit->setFocus();return;}preview();dialog.accept();});
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted) {
            for(int i=0;i<keys.size();++i) {const auto key=QStringLiteral("ui/customTheme/")+keys[i];if(saved[i].isValid())QSettings().setValue(key,saved[i]);else QSettings().remove(key);}
            QSettings().setValue(QStringLiteral("ui/density"),savedDensity);
            if(savedFamily.isValid())QSettings().setValue("ui/fontFamily",savedFamily);else QSettings().remove("ui/fontFamily");
            if(savedSize.isValid())QSettings().setValue("ui/fontSize",savedSize);else QSettings().remove("ui/fontSize");
            applyTheme(previous);
        }
    });

    auto *patternMenu = themeMenu->addMenu(QStringLiteral("대화상자·시작 화면 문양"));
    patternMenu->setObjectName(QStringLiteral("AppPatternSelector"));
    patternMenu->setToolTipsVisible(true);
    auto *patternGroup = new QActionGroup(patternMenu);
    patternGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    const QStringList names={QStringLiteral("달빛 몽환"),QStringLiteral("랩 모눈"),QStringLiteral("트윌 사선"),QStringLiteral("소다 물결"),QStringLiteral("보태니컬 잎"),QStringLiteral("molecule 격자")};
    const QStringList motifDescriptions={QStringLiteral("초승달 · 별빛 · 옅은 빛무리가 떠 있는 꿈속의 하늘"),QStringLiteral("정갈한 실험실 그래프 종이"),QStringLiteral("비스듬히 짜인 가벼운 패브릭"),QStringLiteral("부드럽게 이어지는 잔물결"),QStringLiteral("식물 표본을 닮은 잎사귀"),QStringLiteral("육각 고리와 원자로 이어진 화학 문양")};
    auto applyPattern = [this, toolbar, patternGroup](int index) {
        index = qBound(-1, index, 5);
        for (auto *action : patternGroup->actions()) action->setChecked(action->data().toInt() == index);
        toolbar->setMotif(index);
        QSettings().setValue(QStringLiteral("ui/patternTemplate"), index);
        // A motif change only affects dialog/startup paper, not molecular styles.
        setProperty("appPattern", index);
        uiPattern::synchronizeDialogs(this);
    };
    patternMenu->addAction(QStringLiteral("문양 없음"), this, [applyPattern] { applyPattern(-1); });
    for (int i = 0; i < names.size(); ++i) {
        auto *action = patternMenu->addAction(motifIcon(i), names[i]);
        action->setObjectName(QStringLiteral("PatternTemplate%1").arg(i));
        action->setToolTip(motifDescriptions[i]);
        action->setCheckable(true);
        action->setData(i);
        patternGroup->addAction(action);
    }
    connect(patternGroup, &QActionGroup::triggered, this, [applyPattern](QAction *action) {
        applyPattern(action->isChecked() ? action->data().toInt() : -1);
    });
    auto *pickerMenu = themePicker->menu();
    pickerMenu->setToolTipsVisible(true);
    pickerMenu->addActions(paletteMenu->actions());
    pickerMenu->addSeparator();
    pickerMenu->addAction(customizeTheme);
    pickerMenu->addMenu(patternMenu);

    applyTheme(QSettings().value(QStringLiteral("ui/theme"), 8).toInt());
    if (property("appPattern").toInt() >= 0) applyPattern(property("appPattern").toInt());
    updatePanelActions();
}

void MainWindow::updatePanelActions() {
    if (!m_viewportEditMenu) return;
    m_explorer->setVisible(QSettings().value("ui/showResultNavigator",false).toBool() && m_analysis->currentTab()!=1 && m_analysis->currentTab()!=6 && m_analysis->currentTab()!=7);
    const bool hasStructure = !m_view->molecule().isEmpty();
    for (const auto *name : {"MMOptimizationAction", "QMOptimizationAction",
                             "CopyStructureImage"}) {
        findChild<QAction *>(QString::fromLatin1(name))->setEnabled(hasStructure);
    }
    m_structureTabs->widget(0)->setEnabled(hasStructure);
    m_viewportEditMenu->menuAction()->setEnabled(hasStructure);
    m_structureTabs->findChild<QAction *>(QStringLiteral("DrawCurrentStructure"))->setEnabled(
        hasStructure || !m_drawingMode);
    m_drawPanels->setVisible(m_drawingMode);
    if (auto *drawing = findChild<QAction *>(QStringLiteral("ToggleDrawingTools")))
        drawing->setChecked(m_drawingMode && m_view->drawingArmed());
    if(auto *vdw=findChild<QAction *>("ShowVdwSpheres"))vdw->setChecked(m_view->style().showVdwSpheres);

    const bool bondCentric = m_view->bondCentricMode();
    m_viewportEditMenu->findChild<QAction *>(QStringLiteral("BondCentricTool"))->setChecked(bondCentric);
    for (int mode = 0; mode < 5; ++mode) {
        auto *action = m_viewportEditMenu->findChild<QAction *>(QStringLiteral("GeometryDragTool%1").arg(mode));
        action->setEnabled(hasStructure);
        action->setChecked(m_dragAtoms && m_view->transformMode() == mode);
    }
    m_viewportEditMenu->findChild<QAction *>(QStringLiteral("FreezeOptimizationCore"))->setEnabled(hasStructure);

    const auto placeShortcut = [](QToolButton *button, bool visible) {
        button->setVisible(visible);
    };
    for (auto *action : m_analysisMenu->actions()) {
        if(action->objectName()==QStringLiteral("NtoAnalysisShortcutAction")) {
            const bool available=!m_data.excitedStates.isEmpty();
            action->setEnabled(available);
            auto *button=m_analysisShortcuts->findChild<QToolButton*>(QStringLiteral("NtoAnalysisShortcut"));
            placeShortcut(button,available);
            continue;
        }
        const int index = action->property("analysisTab").toInt();
        action->setChecked(index == m_analysis->currentTab());
        auto *button = m_analysisShortcuts->findChild<QToolButton *>(QStringLiteral("AnalysisShortcut%1").arg(index));
        placeShortcut(button, m_analysis->hasTabData(index));
    }
    m_analysisShortcuts->layout()->invalidate();
    m_analysisShortcuts->updateGeometry();
}

} // namespace youngcraft
