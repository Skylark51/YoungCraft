#pragma once
#include "render/MoleculeView.h"
#include <QDialog>
#include "analysis/PublicationAnalysis.h"
class QListWidget;
class QGridLayout;
class QLabel;
class QDoubleSpinBox;
class QCheckBox;
class QComboBox;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;
class SmokeTest;
namespace youngcraft {
struct CaptureSource { QString name; Molecule molecule; RenderStyle style; CameraState camera; CalculationData data; };
// Own snapshots so source tabs can close or continue animating safely.
class MultiCaptureDialog final : public QDialog {
    friend class ::SmokeTest;
public:
    MultiCaptureDialog(const QVector<CaptureSource> &sources,QWidget *parent=nullptr);
    bool saveSession(const QString &path);
    bool loadSession(const QString &path);
private:
    void createPublicationControls(QVBoxLayout *layout);
    void proposeMappings();
    void editMapping();
    bool alignStructures();
    void applyFocus(int mode);
    void applyPublicationStyle();
    void fitCommonCamera();
    void refreshAnalysis();
    void loadCube(bool orbital);
    void updateSurfaces();
    void showBondAnalysis();
    void showOrbitalTracking();
    void openAnnotatedAnimation();
    void replaceSources(const QVector<CaptureSource> &sources);
    QVector<QVector<int>> m_mappings;
    QVector<bool> m_confirmed;
    QVector<publication::Fit> m_fits;
    QVector<std::shared_ptr<const CubeGrid>> m_spinGrids;
    struct OrbitalCandidate { QString name; QString spin; std::shared_ptr<const CubeGrid> grid; };
    QVector<QVector<OrbitalCandidate>> m_orbitalGrids;
    QVector<std::shared_ptr<const CubeGrid>> m_displayGrids;
    QComboBox *m_preset=nullptr,*m_focusMode=nullptr,*m_surfaceMode=nullptr;
    QDoubleSpinBox *m_iso=nullptr;
    QSpinBox *m_shells=nullptr,*m_pixels=nullptr;
    QCheckBox *m_spinLabels=nullptr,*m_atomLabels=nullptr,*m_distanceLabels=nullptr;
    bool m_updating=false;
    QWidget *m_rotationControls=nullptr;
    QSet<int> m_focus;
    void synchronize(MoleculeView *source);
    void arrange();
    QVector<QImage> renderPanels();
    void exportPanels(bool save,const QString &targetDirectory={});
    QVector<CaptureSource> m_sources;
    QVector<MoleculeView *> m_views;
    QVector<QLabel *> m_names;
    QListWidget *m_list=nullptr;
    QGridLayout *m_grid=nullptr;
    QLabel *m_status=nullptr;
    QDoubleSpinBox *m_width=nullptr;
};
}
