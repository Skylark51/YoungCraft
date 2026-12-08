#include "app/MainWindow.h"

#include "analysis/AnalysisEngine.h"
#include "model/StructureTools.h"
#include <QInputDialog>
#include "app/ParseWorker.h"
#include "animation/AnimationController.h"
#include "export/ImageExporter.h"
#include "render/MoleculeView.h"
#include "ui/AnalysisPanel.h"
#include "ui/StyleEditorDialog.h"

#include <QActionGroup>
#include <QAbstractSpinBox>
#include <QApplication>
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
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextEdit>
#include <QThread>
#include <QTabWidget>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <functional>

namespace youngcraft {

void MainWindow::createMenus() {
    auto add = [](QMenu *menu, const QString &text, const QKeySequence &shortcut,
                  const std::function<void()> &function) {
        auto *action = menu->addAction(text);
        if (!shortcut.isEmpty()) action->setShortcut(shortcut);
        action->setShortcutVisibleInContextMenu(true);
        QObject::connect(action, &QAction::triggered, function);
        return action;
    };

    QMenu *file = menuBar()->addMenu(QStringLiteral("파일"));
    file->setObjectName(QStringLiteral("FileMenu"));
    add(file, QStringLiteral("새 구조 그리기"), QKeySequence(QStringLiteral("Ctrl+N")), [this] { newDrawingDocument(); })
        ->setObjectName(QStringLiteral("NewStructure"));
    add(file, QStringLiteral("새로 비우기"), {}, [this] { clearDocument(); });
    add(file, QStringLiteral("파일 열기"), QKeySequence(QStringLiteral("Ctrl+O")), [this] { openFile(); })
        ->setObjectName(QStringLiteral("OpenStructureFile"));
    add(file, QStringLiteral("프로젝트 · Reaction Pathway"), QKeySequence(QStringLiteral("Ctrl+Shift+P")),
        [this] { openProjectLibrary(); })->setObjectName(QStringLiteral("ProjectLibraryAction"));
    m_recentMenu = file->addMenu(QStringLiteral("최근 파일 다시 열기"));
    m_recentMenu->setObjectName(QStringLiteral("RecentFilesMenu"));
    const QStringList recent = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString &path : recent) {
        if (QFileInfo::exists(path)) add(m_recentMenu, QFileInfo(path).fileName(), {}, [this, path] { openFile(path); });
    }
    add(file, QStringLiteral("여러 파일 열기"), {}, [this] {
        const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("여러 파일 열기"), {}, FileDispatcher::openFilter());
        for (const auto &path : paths) openFile(path);
    })->setObjectName(QStringLiteral("OpenMultipleFiles"));
    auto *newWindow = add(file, QStringLiteral("새 창"), {}, [] {
        auto *window = new MainWindow;
        window->setAttribute(Qt::WA_DeleteOnClose);
        window->show();
        window->raise();
        window->activateWindow();
    });
    newWindow->setShortcuts({QKeySequence(QStringLiteral("Ctrl+T")), QKeySequence(QStringLiteral("Ctrl+Shift+N"))});
    newWindow->setAutoRepeat(false);
    add(file, QStringLiteral("마지막으로 닫은 창 다시 열기"), QKeySequence(QStringLiteral("Ctrl+Shift+T")),
        [this] { reopenClosedWindow(); })->setAutoRepeat(false);
    add(file, QStringLiteral("현재 탭을 새 창으로 분리"), {}, [this] { detachDocument(m_documentTabs->currentIndex()); });
    add(file, QStringLiteral("현재 탭 닫기"), QKeySequence(QStringLiteral("Ctrl+W")), [this] { closeDocument(m_documentTabs->currentIndex()); });
    add(file, QStringLiteral("다음 문서 탭"), QKeySequence(QStringLiteral("Ctrl+Tab")), [this] {
        if (m_documentTabs->count()) m_documentTabs->setCurrentIndex((m_documentTabs->currentIndex() + 1) % m_documentTabs->count());
    });
    add(file, QStringLiteral("저장… (그림 / XYZ)"), QKeySequence(QStringLiteral("Ctrl+S")), [this] { saveStructure(); })
        ->setObjectName(QStringLiteral("SaveStructureImage"));
    auto *exports = file->addMenu(QStringLiteral("내보내기"));
    exports->setObjectName(QStringLiteral("ToolbarExportMenu"));
    exports->setToolTipsVisible(true);
    add(exports, QStringLiteral("그림 저장…"), QKeySequence(QStringLiteral("Ctrl+Q")), [this] { saveImage(); })
        ->setObjectName(QStringLiteral("SaveImageDirect"));
    add(exports, QStringLiteral("XYZ 좌표 저장…"), {}, [this] { saveXYZ(); })
        ->setObjectName(QStringLiteral("SaveXYZDirect"));
    add(file, QStringLiteral("여러 파일 저장"), {}, [this] { showToolMessage(QStringLiteral("여러 파일 저장"), QStringLiteral("현재 문서의 여러 객체 저장은 그림 내보내기 대화상자에서 순차적으로 지원할 예정입니다.")); });
    file->addSeparator();
    add(file, QStringLiteral("종료"), {}, [this] { close(); });

    QMenu *edit = menuBar()->addMenu(QStringLiteral("편집"));
    edit->setObjectName(QStringLiteral("EditMenu"));
    add(edit, QStringLiteral("실행 취소"), QKeySequence(QStringLiteral("Ctrl+Z")), [this] { undoDrawingEdit(); });
    auto *redo = add(edit, QStringLiteral("다시 실행"), QKeySequence(QStringLiteral("Ctrl+Y")), [this] { redoDrawingEdit(); });
    redo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    // A tab uses Qt's right-aligned shortcut column; keep both existing bindings visible.
    redo->setText(QStringLiteral("다시 실행\t%1 / %2").arg(redo->shortcuts()[0].toString(QKeySequence::NativeText),
                                                       redo->shortcuts()[1].toString(QKeySequence::NativeText)));
    redo->setIconText(QStringLiteral("다시 실행"));
    edit->addSeparator();
    add(edit, QStringLiteral("선택 fragment 복사"), QKeySequence(QStringLiteral("Ctrl+C")), [this] { copyStructureFragment(); })->setObjectName("CopyStructureFragment");
    add(edit, QStringLiteral("molecule fragment 붙여넣기"), QKeySequence(QStringLiteral("Ctrl+V")), [this] { pasteStructureFragment(); })->setObjectName("PasteStructureFragment");
    add(edit, QStringLiteral("선택 삭제"), QKeySequence(QStringLiteral("Delete")), [this] { if(!isTextInputFocused())deleteSelection(); });
    edit->addSeparator();
    auto *build = edit->addMenu(QStringLiteral("구조 생성"));
    build->setObjectName(QStringLiteral("EditBuildMenu"));
    auto *selection = edit->addMenu(QStringLiteral("원자 선택"));
    selection->setObjectName(QStringLiteral("EditSelectionMenu"));
    auto *fragments = edit->addMenu(QStringLiteral("fragment 편집"));
    fragments->setObjectName(QStringLiteral("EditFragmentsMenu"));
    auto *coordinates = edit->addMenu(QStringLiteral("좌표·이동"));
    coordinates->setObjectName(QStringLiteral("EditCoordinatesMenu"));
    auto *bonds = edit->addMenu(QStringLiteral("결합 편집"));
    bonds->setObjectName(QStringLiteral("EditBondsMenu"));
    auto *capture = edit->addMenu(QStringLiteral("이미지·애니메이션"));
    capture->setObjectName(QStringLiteral("EditCaptureMenu"));
    auto *mechanism = add(capture, QStringLiteral("전체 메커니즘 애니메이션…"), {}, [this] { openMechanismAnimation(); });
    mechanism->setObjectName(QStringLiteral("OpenMechanismAnimation"));
    mechanism->setToolTip(QStringLiteral("반응 경로 애니메이션 제작 · 발표용 장면에서 PowerPoint(.pptx) 내보내기"));
    // Reuse the action so every menu path shows Ctrl+N without duplicate registration.
    build->addAction(findChild<QAction *>(QStringLiteral("NewStructure")));
    add(build, QStringLiteral("원자 추가"), {}, [this] { if (!m_drawingMode) newDrawingDocument(m_view->molecule()); else setStatus(QStringLiteral("빈 곳을 클릭하여 원자를 추가하세요.")); });
    add(build, QStringLiteral("fragment / 리간드 라이브러리…"), {}, [this] { openFragmentBrowser(); })
        ->setObjectName(QStringLiteral("InsertFragmentAction"));
    add(build, QStringLiteral("Complex 템플릿 적용..."), {}, [this] { buildLabComplex(); });
    add(bonds, QStringLiteral("결합 추가/삭제"), QKeySequence(QStringLiteral("Ctrl+B")), [this] { toggleSelectedBond(); });
    add(selection, QStringLiteral("전체 선택"), QKeySequence::SelectAll, [this] {
        if (isTextInputFocused() || !m_view) return;
        QSet<int> visible;
        const auto &molecule=m_view->molecule();
        for (int i=0;i<molecule.atoms.size();++i)
            if (molecule.atoms[i].visible && (m_view->style().showHydrogen || molecule.atoms[i].atomicNumber!=1))
                visible.insert(i);
        applyAtomSelection(visible);
    })->setObjectName(QStringLiteral("SelectAllVisibleAtoms"));
    auto *flexible = selection->addMenu(QStringLiteral("유연한 선택"));
    for (const auto &entry : {qMakePair(QStringLiteral("수소만 선택"), 1), qMakePair(QStringLiteral("수소 이외 원자 선택"), -1)})
        add(flexible, entry.first, {}, [this, entry] { QSet<int> ids; const auto &atoms=m_view->molecule().atoms; for(int i=0;i<atoms.size();++i) if(entry.second==1 ? atoms[i].atomicNumber==1 : atoms[i].atomicNumber!=1) ids.insert(i); applyAtomSelection(ids); });
    add(flexible, QStringLiteral("원소로 선택..."), {}, [this] {
        QStringList elements;for(const auto &a:m_view->molecule().atoms)if(!elements.contains(a.element))elements<<a.element;
        if(elements.isEmpty())return;bool ok=false;auto element=QInputDialog::getItem(this,QStringLiteral("원소로 선택"),QStringLiteral("원소"),elements,0,false,&ok);if(!ok)return;
        QSet<int> ids;for(int i=0;i<m_view->molecule().atoms.size();++i)if(m_view->molecule().atoms[i].element==element)ids.insert(i);applyAtomSelection(ids);
    });
    add(selection, QStringLiteral("선택 해제"), {}, [this] { applyAtomSelection({}); });
    add(selection, QStringLiteral("선택 확장"), {}, [this] { applyAtomSelection(StructureTools::expand(m_view->molecule(),selectedStructureAtoms())); });
    add(selection, QStringLiteral("선택 반전"), {}, [this] { applyAtomSelection(StructureTools::invert(m_view->molecule(),selectedStructureAtoms())); });
    add(fragments, QStringLiteral("선택 원자 일괄 작업"), {}, [this] { changeSelectionElement(); });
    add(fragments, QStringLiteral("선택 fragment을 molecule fragment 데이터베이스에 추가"), {}, [this] { setStatus(QStringLiteral("선택 fragment을 molecule fragment 데이터베이스에 추가")); });
    add(fragments, QStringLiteral("선택 원자 중심에 더미 원자 추가"), {}, [this] { setStatus(QStringLiteral("더미 원자 추가")); });
    add(fragments, QStringLiteral("선택 molecule fragment 중첩"), {}, [this] { setStatus(QStringLiteral("선택 molecule fragment 중첩")); });
    add(fragments, QStringLiteral("두 그룹 결합"), {}, [this] { setStatus(QStringLiteral("두 그룹 결합")); });
    add(selection, QStringLiteral("선택 원자에 결합된 원자 전체 선택"), {}, [this] { applyAtomSelection(StructureTools::expand(m_view->molecule(),selectedStructureAtoms(),true)); });
    add(coordinates, QStringLiteral("벡터/평면 관련 작업"), {}, [this] { setStatus(QStringLiteral("벡터/평면 관련 작업")); });
    add(coordinates, QStringLiteral("원자 좌표 평행이동"), {}, [this] { manipulateSelection(); });
    add(coordinates, QStringLiteral("원자 좌표에 작은 무작위 변위 추가"), {}, [this] { setStatus(QStringLiteral("무작위 변위 추가")); });
    add(coordinates, QStringLiteral("원자 순서 빠른 재배열"), {}, [this] { setStatus(QStringLiteral("원자 순서 빠른 재배열")); });
    add(bonds, QStringLiteral("결합 재계산"), {}, [this] { recountBonds(false); });
    add(bonds, QStringLiteral("전체 초기화 후 결합 재계산"), {}, [this] { recountBonds(true); });
    add(bonds, QStringLiteral("모든 결합 지우기"), {}, [this] { Molecule edited = m_view->molecule(); edited.bonds.clear(); commitEditedMolecule(edited, true); });
    add(coordinates, QStringLiteral("점군 설정"), {}, [this] { setStatus(QStringLiteral("점군 설정")); });
    add(coordinates, QStringLiteral("주축 설정"), {}, [this] { setStatus(QStringLiteral("주축 설정")); });
    add(coordinates, QStringLiteral("원자 드래그"), QKeySequence(QStringLiteral("Ctrl+D")), [this] { setAtomDragMode(!m_dragAtoms); });
    add(coordinates, QStringLiteral("드래그 방식"), {}, [this] { setStatus(QStringLiteral("드래그 방식: 화면 평면")); });
    add(coordinates, QStringLiteral("선택 축을 따라 회전"), {}, [this] { setStatus(QStringLiteral("선택 축을 따라 회전")); });
    add(capture, QStringLiteral("TS 애니메이션 복사"), QKeySequence(QStringLiteral("Ctrl+Shift+I")), [this] { copyAnimation(); })->setObjectName("CopyTSAnimation");
    add(capture, QStringLiteral("이미지 복사"), QKeySequence(QStringLiteral("Ctrl+I")), [this] { copyImage(); })
        ->setObjectName(QStringLiteral("CopyStructureImage"));
    add(capture, QStringLiteral("맞춤 캡처 (IRC · TS · IRC)"), QKeySequence(QStringLiteral("Ctrl+Alt+I")), [this] { openReactionCapture(); })
        ->setObjectName(QStringLiteral("CustomStructureCapture"));
    add(capture, QStringLiteral("논문 그림 / 반응 비교…"), QKeySequence(QStringLiteral("Ctrl+Shift+F")), [this] { openMultiCapture(); })
        ->setObjectName(QStringLiteral("OpenMultiCapture"));
    // The toolbar reparents menu access; keep the shortcut associated with this window.
    addAction(findChild<QAction *>(QStringLiteral("OpenMultiCapture")));

    edit->addSeparator();
    createBuildMenu();

    QMenu *view = menuBar()->addMenu(QStringLiteral("보기"));
    view->setObjectName(QStringLiteral("ViewMenu"));
    m_syncViewsAction = view->addAction(QStringLiteral("뷰 동기화"));
    m_syncViewsAction->setObjectName(QStringLiteral("SyncMatchingAtomViews"));
    m_syncViewsAction->setCheckable(true);
    m_syncViewsAction->setToolTip(QStringLiteral("원자 수가 같은 탭의 회전·확대·이동·원근 설정 동기화"));
    connect(m_syncViewsAction, &QAction::toggled, this, [this](bool enabled) {
        m_sharedCameras.clear();
        if (enabled) synchronizeViews(m_view);
        setStatus(enabled ? QStringLiteral("뷰 동기화 켜짐 · 원자 수가 같은 탭에 적용")
                          : QStringLiteral("뷰 동기화 꺼짐"));
    });
    view->addAction(m_explorerDock->toggleViewAction());
    m_explorerDock->toggleViewAction()->setText(QStringLiteral("왼쪽 · 계산 결과"));
    view->addAction(m_structureDock->toggleViewAction());
    m_structureDock->toggleViewAction()->setText(QStringLiteral("오른쪽 · 구조 도구"));
    add(view, QStringLiteral("기본 패널 배치 복원"), {}, [this] {
        addDockWidget(Qt::LeftDockWidgetArea, m_explorerDock);
        addDockWidget(Qt::RightDockWidgetArea, m_structureDock);
        m_explorerDock->show();
        m_structureDock->show();
        resizeDocks({m_explorerDock, m_structureDock}, {280, 208}, Qt::Horizontal);
        setStatus(QStringLiteral("기본 패널 배치를 복원했습니다"));
    })->setObjectName(QStringLiteral("RestorePanelLayout"));
    view->addSeparator();
    auto *projectionGroup = new QActionGroup(this);
    projectionGroup->setExclusive(true);
    auto *orthographic = add(view, QStringLiteral("직교 보기"), {}, [this] { setPerspective(false); });
    auto *isometric = add(view, QStringLiteral("등각 보기"), {}, [this] { setPerspective(false); m_view->isometricView(); });
    auto *perspective = add(view, QStringLiteral("원근 보기"), {}, [this] { setPerspective(true); });
    for (QAction *action : {orthographic, isometric, perspective}) { action->setCheckable(true); projectionGroup->addAction(action); }
    isometric->setObjectName("IsometricView");
    isometric->setToolTip(QStringLiteral("X·Y·Z 세 축이 같은 길이로 보이는 대각선 시점"));
    perspective->setChecked(m_style.perspective);
    view->addSeparator();
    add(view, QStringLiteral("회전 중심 갱신"), QKeySequence(QStringLiteral("Num5")), [this] { m_view->updateRotationCenter(); });
    add(view, QStringLiteral("베스트 뷰"), QKeySequence(QStringLiteral("Enter")), [this] { m_view->bestView(); })
        ->setObjectName(QStringLiteral("BestStructureView"));
    add(view, QStringLiteral("중앙 정렬"), QKeySequence(QStringLiteral("Space")), [this] { m_view->centerOnMolecule(); })
        ->setObjectName(QStringLiteral("CenterStructureView"));
    add(view, QStringLiteral("카메라 위치 직접 지정"), {}, [this] { showToolMessage(QStringLiteral("카메라 위치 직접 지정"), QStringLiteral("마우스 드래그와 휠로 카메라를 조정할 수 있습니다.")); });
    add(view, QStringLiteral("카메라 위치 클립보드 저장"), {}, [this] { m_view->saveCameraToClipboard(); setStatus(QStringLiteral("카메라 위치를 클립보드에 저장했습니다")); });
    add(view, QStringLiteral("카메라 위치 클립보드 복원"), {}, [this] { m_view->restoreCameraFromClipboard(); });
    view->addAction(findChild<QAction *>(QStringLiteral("SaveImageDirect")));
    auto *axes = add(view, QStringLiteral("축 표시"), {}, [this] { m_style.showAxes = !m_style.showAxes; applyStyle(m_style); }); axes->setCheckable(true); axes->setChecked(m_style.showAxes);
    auto *centerAxes = add(view, QStringLiteral("molecule 중심으로 축 이동"), {}, [this] { m_style.centerAxes = !m_style.centerAxes; applyStyle(m_style); }); centerAxes->setCheckable(true); centerAxes->setChecked(m_style.centerAxes);
    auto *showHydrogen = view->addAction(QStringLiteral("수소 표시"));
    showHydrogen->setCheckable(true);
    showHydrogen->setChecked(m_style.showHydrogen);
    connect(showHydrogen, &QAction::triggered, this, [this](bool checked) {
        m_style.showHydrogen = checked;
        applyStyle(m_style);
    });
    QMenu *labels = view->addMenu(QStringLiteral("원자/결합 라벨"));
    m_atomLabelsMenu = labels->addMenu(QStringLiteral("원자 라벨"));
    m_atomLabelsMenu->setObjectName(QStringLiteral("AtomLabelsMenu"));
    auto *atomLabelModes = new QActionGroup(m_atomLabelsMenu);
    const auto addAtomLabelMode = [&](const char *name, const QString &text, bool numbers, bool symbols) {
        auto *mode = m_atomLabelsMenu->addAction(text);
        mode->setObjectName(QString::fromLatin1(name));
        mode->setCheckable(true);
        mode->setProperty("atomNumbers", numbers);
        mode->setProperty("elementSymbols", symbols);
        atomLabelModes->addAction(mode);
        connect(mode, &QAction::triggered, this, [this, numbers, symbols] {
            m_style.showLabels = numbers;
            m_style.showElementSymbols = symbols;
            applyStyle(m_style);
        });
    };
    addAtomLabelMode("HideAtomLabels", QStringLiteral("숨기기"), false, false);
    addAtomLabelMode("ShowAtomNumbers", QStringLiteral("원자 번호 (1)"), true, false);
    addAtomLabelMode("ShowElementSymbols", QStringLiteral("원소 기호 (C)"), false, true);
    addAtomLabelMode("ShowAtomSymbolsAndNumbers", QStringLiteral("원소 기호 + 번호 (C1)"), true, true);
    updateAtomLabelMenu();
    auto *propertyLabels = add(labels, QStringLiteral("전하/스핀 밀도 표시"), {}, [this] { m_style.showProperties = !m_style.showProperties; applyStyle(m_style); }); propertyLabels->setCheckable(true); propertyLabels->setChecked(m_style.showProperties);
    m_geometryAction=add(view, QStringLiteral("구조 파라미터(거리/각/이면각) 표시"), {}, [this] { toggleGeometryMode(); });m_geometryAction->setCheckable(true);
    auto *vdw = add(view, QStringLiteral("반데르발스 구 표시"), {}, [this] { m_style.showVdwSpheres = !m_style.showVdwSpheres; applyStyle(m_style); if(m_style.showVdwSpheres)m_view->bestView(); }); vdw->setObjectName("ShowVdwSpheres"); vdw->setToolTip(QStringLiteral("원소별 반데르발스 반지름으로 공간 채움 표시 · 다시 누르면 기존 스타일 복원")); vdw->setCheckable(true); vdw->setChecked(m_style.showVdwSpheres);
    add(view, QStringLiteral("현재 caption/object를 복제하여 다중 객체 그림 제작"), {}, [this] { setStatus(QStringLiteral("다중 객체 그림 제작")); });
    add(view, QStringLiteral("벡터/등가면을 고정/복제하여 다중 객체 그림 제작"), {}, [this] { setStatus(QStringLiteral("벡터/등가면 객체 복제")); });
    m_atomFocusMenu = view->addMenu(QStringLiteral("선택 원자 강조"));
    m_atomFocusMenu->setObjectName(QStringLiteral("AtomFocusMenu"));
    m_atomFocusAllWindows = m_atomFocusMenu->addAction(QStringLiteral("열린 모든 창·탭에 적용 (같은 원자 수·원소 순서)"));
    m_atomFocusAllWindows->setObjectName(QStringLiteral("AtomFocusAllWindows"));
    m_atomFocusAllWindows->setCheckable(true);
    m_atomFocusAllWindows->setChecked(true);
    m_atomFocusAllWindows->setToolTip(QStringLiteral("체크 해제 시 현재 탭만 적용. 같은 원소끼리의 실제 원자 대응은 입력 파일의 순서를 따릅니다."));
    m_atomFocusMenu->addSeparator();
    auto *focusHide = add(m_atomFocusMenu, QStringLiteral("선택 원자만 표시 (나머지 숨기기)"), {}, [this] { emphasizeSelectedAtoms(0); });
    focusHide->setObjectName(QStringLiteral("AtomFocusHideOthers"));
    auto *focusDim = add(m_atomFocusMenu, QStringLiteral("선택 외 원자 반투명 (불투명도 20%)"), {}, [this] { emphasizeSelectedAtoms(1); });
    focusDim->setObjectName(QStringLiteral("AtomFocusDimOthers"));
    auto *focusReset = add(m_atomFocusMenu, QStringLiteral("원자 표시·불투명도 모두 복원"), {}, [this] { emphasizeSelectedAtoms(2); });
    focusReset->setObjectName(QStringLiteral("AtomFocusRestore"));
    QMenu *hideAtoms = view->addMenu(QStringLiteral("특정 원자 숨기기"));
    add(hideAtoms, QStringLiteral("선택한 수소 제외 숨기기"), {}, [this, showHydrogen] {
        auto selected = m_view->selection().atoms;
        const int picked = m_view->selectedAtom();
        if (selected.isEmpty() && picked >= 0) selected.insert(picked);
        QSet<int> keptHydrogens;
        for (int index : selected)
            if (index >= 0 && index < m_data.molecule.atoms.size() &&
                m_data.molecule.atoms[index].atomicNumber == 1) keptHydrogens.insert(index);
        if (keptHydrogens.isEmpty()) {
            setStatus(QStringLiteral("남길 수소를 먼저 선택하세요. Shift/Ctrl로 여러 수소를 선택할 수 있습니다."));
            return;
        }
        for (int i = 0; i < m_data.molecule.atoms.size(); ++i)
            if (m_data.molecule.atoms[i].atomicNumber == 1)
                m_data.molecule.atoms[i].visible = keptHydrogens.contains(i);
        updateAtomVisibility();
        m_style.showHydrogen = true;
        applyStyle(m_style);
        showHydrogen->setChecked(true);
        setStatus(QStringLiteral("선택한 수소 %1개를 제외한 수소를 숨겼습니다.").arg(keptHydrogens.size()));
    })->setObjectName(QStringLiteral("HideUnselectedHydrogens"));
    add(hideAtoms, QStringLiteral("모든 수소 숨기기"), {}, [this, showHydrogen] {
        m_style.showHydrogen = false;
        applyStyle(m_style);
        showHydrogen->setChecked(false);
    });
    add(hideAtoms, QStringLiteral("탄소에 결합된 수소 숨기기"), {}, [this] {
        setCarbonHydrogensVisible(false);
    })->setObjectName(QStringLiteral("HideCarbonHydrogens"));
    add(hideAtoms, QStringLiteral("수소 숨기기 초기화 (C–H)"), {}, [this] {
        setCarbonHydrogensVisible(true);
    })->setObjectName(QStringLiteral("RestoreCarbonHydrogens"));
    add(hideAtoms, QStringLiteral("더미 원자 숨기기"), {}, [this] {
        for (Atom &atom : m_data.molecule.atoms)
            if (atom.atomicNumber <= 0) atom.visible = false;
        updateAtomVisibility();
    });
    add(hideAtoms, QStringLiteral("선택 원자 숨기기"), {}, [this] {
        auto selected = selectedStructureAtoms();
        const int picked = m_view->selectedAtom();
        if (selected.isEmpty() && picked >= 0 && picked < m_data.molecule.atoms.size()) selected.insert(picked);
        if (selected.isEmpty()) {
            setStatus(QStringLiteral("선택된 원자가 없습니다"));
            return;
        }
        for (int index : selected) m_data.molecule.atoms[index].visible = false;
        updateAtomVisibility();
    });
    hideAtoms->addSeparator();
    add(hideAtoms, QStringLiteral("숨긴 원자 모두 복원"), {}, [this, showHydrogen] {
        for (Atom &atom : m_data.molecule.atoms) atom.visible = true;
        m_style.showHydrogen = true;
        updateAtomVisibility();
        applyStyle(m_style);
        showHydrogen->setChecked(true);
    });
    add(view, QStringLiteral("도구 모음 표시 설정"), {}, [this] {
        setStatus(QStringLiteral("도구 모음 표시 설정은 현재 창 상태로 저장됩니다."));
    });

    QMenu *display = menuBar()->addMenu(QStringLiteral("표시 스타일"));
    display->setObjectName(QStringLiteral("DisplayPresets"));
    auto *presetGroup = new QActionGroup(display);
    for (const QString &name : StyleManager::presetNames()) {
        auto *action = add(display, name, {}, [this, name] { choosePreset(name); });
        action->setCheckable(true);
        presetGroup->addAction(action);
    }
    connect(display, &QMenu::aboutToShow, this, [this, display] {
        for (QAction *action : display->actions()) action->setChecked(action->text() == m_style.name);
    });

    QMenu *tools = menuBar()->addMenu(QStringLiteral("도구"));
    add(tools, QStringLiteral("xTB 계산…"), {}, [this] { startXtbCalculation(); })
        ->setObjectName(QStringLiteral("QMOptimizationAction"));
    add(tools, QStringLiteral("MM 구조 최적화…"), QKeySequence(QStringLiteral("Ctrl+Alt+O")), [this] { startMMOptimization(); })
        ->setObjectName(QStringLiteral("MMOptimizationAction"));
    add(tools, QStringLiteral("사용자 지정 기하학 파라미터(거리/각도/이면각) 적용"), {}, [this] { if(!m_geometryMode)toggleGeometryMode();else setStatus(QStringLiteral("구조 파라미터 편집: 원자를 순서대로 2–4개 선택하세요.")); });
    add(tools, QStringLiteral("Z-matrix 생성"), {}, [this] { showZMatrix(); })->setObjectName("BuildZMatrix");
    add(tools, QStringLiteral("GED 도구의 기본 골격"), {}, [this] { setStatus(QStringLiteral("GED 도구 기본 골격")); });
    add(tools, QStringLiteral("결정학 도구의 기본 골격"), {}, [this] { setStatus(QStringLiteral("결정학 도구 기본 골격")); });
    add(tools, QStringLiteral("애니메이션 저장…"), {}, [this] { exportAnimation(); })
        ->setObjectName(QStringLiteral("ExportAnimationAction"));
    add(tools, QStringLiteral("데이터 요약"), {}, [this] { showToolMessage(QStringLiteral("데이터 요약"), AnalysisEngine::summary(m_data)); });
    add(tools, QStringLiteral("계산 입력파일 구역 생성"), {}, [this] { createGaussianInput(); });
    add(tools, QStringLiteral("molecule fragment 추출기"), {}, [this] { extractStructureFragments(); });
    tools->addSeparator();
    add(tools, QStringLiteral("구조 비교"), {}, [this] { setStatus(QStringLiteral("구조 비교")); });
    add(tools, QStringLiteral("구조 결합"), {}, [this] { setStatus(QStringLiteral("구조 결합")); });
    add(tools, QStringLiteral("molecular mass 계산"), {}, [this] { showMolecularInformation(); })->setObjectName("MolecularInformationAction");
    add(tools, QStringLiteral("관성모멘트 계산"), {}, [this] { const QVector3D i = AnalysisEngine::principalMomentApproximation(m_data.molecule); setStatus(QStringLiteral("관성모멘트 근사: %1 / %2 / %3").arg(i.x(), 0, 'f', 3).arg(i.y(), 0, 'f', 3).arg(i.z(), 0, 'f', 3)); });
    add(tools, QStringLiteral("충돌 직경 계산"), {}, [this] { setStatus(QStringLiteral("충돌 직경 근사: %1 Å").arg(AnalysisEngine::collisionDiameter(m_data.molecule), 0, 'f', 3)); });
    add(tools, QStringLiteral("molecule 면적 계산"), {}, [this] { setStatus(QStringLiteral("molecule 면적 근사: %1 Å²").arg(AnalysisEngine::molecularAreaApproximation(m_data.molecule), 0, 'f', 3)); });
    add(tools, QStringLiteral("반데르발스 반지름 표"), {}, [this] {
        QString table;
        for (int i = 1; i <= 36; ++i) table += QStringLiteral("%1  %2 Å\n").arg(elementSymbol(i), -3).arg(vanDerWaalsRadius(i), 0, 'f', 2);
        showToolMessage(QStringLiteral("반데르발스 반지름 표"), table);
    });
    tools->addSeparator();
    add(tools, QStringLiteral("간단 유틸리티"), {}, [this] { setStatus(QStringLiteral("간단 유틸리티")); });
    add(tools, QStringLiteral("스크립트"), {}, [this] { setStatus(QStringLiteral("스크립트")); });
    add(tools, QStringLiteral("잘못 인식된 결합 수정 도구"), {}, [this] { setStatus(QStringLiteral("결합 cutoff는 표시 스타일/환경설정에서 조정할 수 있습니다")); });
    add(tools, QStringLiteral("파일 연결 설정"), {}, [this] { setStatus(QStringLiteral("Windows 파일 연결 설정은 휴대용 배포 정책상 직접 변경하지 않습니다")); });
    add(tools, QStringLiteral("사용자 그래프 유틸리티"), {}, [this] { setStatus(QStringLiteral("사용자 그래프 유틸리티")); });
    add(tools, QStringLiteral("작업 기록/보관"), {}, [this] { setStatus(QStringLiteral("작업 기록/보관")); });

    auto *orbitals = new QMenu(QStringLiteral("Orbitals"), this);
    orbitals->setObjectName("OrbitalToolsMenu");
    orbitals->addAction(QStringLiteral("FMO / MEP / NBO / Wiberg"), this, [this] {
        m_analysis->setCurrentTab(6); m_explorerDock->show(); m_explorerDock->raise();
    });
    orbitals->addAction(QStringLiteral("CHK 변환 / FCHK / cube 열기…"), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Orbitals"), {},
            QStringLiteral("Checkpoint / cube (*.chk *.fchk *.fch *.cube *.cub);;Gaussian output (*.out *.log)"));
        if (!path.isEmpty()) openFile(path);
    })->setObjectName(QStringLiteral("OpenOrbitalFile"));
    auto *settingsAction=new QAction(QStringLiteral("환경설정"),this);
    settingsAction->setObjectName("ApplicationSettingsAction");
    connect(settingsAction,&QAction::triggered,this,&MainWindow::openStyleEditor);
    QMenu *help = menuBar()->addMenu(QStringLiteral("도움말"));
    add(help,QStringLiteral("도움말 / Help (F1)"),{},[this]{showHelp();});
    add(help, QStringLiteral("Youngcraft 정보"), {}, [this] { showToolMessage(QStringLiteral("Youngcraft 정보"), QStringLiteral("Made by Youngseob Lee, Since 2026, only for JBNU and BIOCC")); });
}

} // namespace youngcraft
