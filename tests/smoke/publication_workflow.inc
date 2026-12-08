// All artifacts are flat in the designated existing build directory; no temporary folders.
namespace {
Molecule publicationFixture() {
    Molecule m;m.atoms={{1,26,"Fe",{0,0,0}},{2,8,"O",{1.8f,0,0}},{3,7,"N",{0,1.7f,0}},{4,6,"C",{0,0,2}}};
    m.atoms[0].spinDensity=.8;m.atoms[1].spinDensity=-.15;m.setBond(0,1,1);m.setBond(0,2,1);m.setBond(0,3,1);return m;
}
QString publicationArtifact(const QString &name){return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../"+name);}
std::shared_ptr<CubeGrid> publicationCube(const Molecule &m) {
    auto g=std::make_shared<CubeGrid>();g->molecule=m;g->origin={-3,-3,-3};g->nx=g->ny=g->nz=13;g->axisX={.5f,0,0};g->axisY={0,.5f,0};g->axisZ={0,0,.5f};g->valid=true;
    for(int z=0;z<13;++z)for(int y=0;y<13;++y)for(int x=0;x<13;++x){auto p=g->origin+QVector3D(.5f*x,.5f*y,.5f*z);const float v=float(p.x()*std::exp(-p.lengthSquared()));g->values<<v;g->minValue=qMin(g->minValue,v);g->maxValue=qMax(g->maxValue,v);}return g;
}
}
void SmokeTest::publicationFigureWorkflow() {
    const auto path=publicationArtifact("publication-session.ycfigure"),invalid=publicationArtifact("publication-invalid.ycfigure");QVERIFY(!QFileInfo::exists(path));QVERIFY(!QFileInfo::exists(invalid));auto clean=qScopeGuard([&]{QFile::remove(path);QFile::remove(invalid);});
    const auto original=publicationFixture();auto rotated=original;auto r=QQuaternion::fromEulerAngles(31,72,-43);for(auto &a:rotated.atoms)a.position=r.rotatedVector(a.position)+QVector3D(4,-2,3);
    MainWindow parent;auto *d=new MultiCaptureDialog({{"RC",original,{},{}},{"TS",rotated,{},{}}},&parent);d->show();QTest::qWait(150);
    if(!d->m_views[0]->isValid()&&QGuiApplication::platformName()=="offscreen")QSKIP("Offscreen platform has no OpenGL context; validated on native Windows.");
    QCOMPARE(d->m_mappings[1],QVector<int>({0,1,2,3}));QVERIFY(d->m_confirmed[1]);d->m_preset->setCurrentIndex(1);QVERIFY(!d->m_views[0]->style().perspective);
    d->m_views[0]->selection().atoms={0,1,2};QVERIFY(d->alignStructures());QVERIFY(d->m_fits[1].rmsd<1e-5);
    for(int i=0;i<4;++i)QVERIFY((d->m_views[0]->molecule().atoms[i].position-d->m_views[1]->molecule().atoms[i].position).length()<1e-5);
    d->m_focus={0};d->m_shells->setValue(0);d->m_focusMode->setCurrentIndex(2);d->applyFocus(2);QCOMPARE(d->m_views[1]->molecule().atoms[1].displayOpacity,.15f);
    d->m_atomLabels->setChecked(true);d->m_spinLabels->setChecked(true);QCOMPARE(d->m_views[1]->molecule().atoms[1].label,QString("O2"));
    d->m_spinGrids[0]=publicationCube(original);const auto beforeSurface=d->m_views[0]->cameraState();d->m_surfaceMode->setCurrentIndex(1);d->updateSurfaces();QVERIFY(d->m_views[0]->m_cubeGrid);QTRY_VERIFY_WITH_TIMEOUT(d->m_views[0]->m_positiveSurface,5000);QCOMPARE(d->m_views[0]->cameraState().rotation,beforeSurface.rotation);QCOMPARE(d->m_views[0]->cameraState().orthoScale,beforeSurface.orthoScale);
    d->m_orbitalGrids[0].push_back({"MO17","Alpha",publicationCube(original)});d->m_displayGrids[0]=publicationCube(original);
    d->m_pixels->setValue(512);QVERIFY(d->saveSession(path));const auto camera=d->m_views[0]->cameraState();
    d->m_views[0]->setCameraState({});d->m_atomLabels->setChecked(false);QVERIFY(d->loadSession(path));QCOMPARE(d->m_views[0]->cameraState().orthoScale,camera.orthoScale);QVERIFY(d->m_atomLabels->isChecked());QCOMPARE(d->m_views[1]->molecule().atoms[1].label,QString("O2"));QCOMPARE(d->m_spinGrids[0]->values,publicationCube(original)->values);QCOMPARE(d->m_orbitalGrids[0][0].name,QString("MO17"));
    // Rotation controls must use the replacement views after session load.
    auto before=d->m_views[0]->cameraState().rotation;d->findChild<QPushButton*>("CaptureRotatePlus")->click();QVERIFY(before!=d->m_views[0]->cameraState().rotation);
    QFile broken(invalid);QVERIFY(broken.open(QIODevice::WriteOnly));broken.write("{\"format\":\"YoungcraftFigure\",\"version\":1}");broken.close();QVERIFY(!d->loadSession(invalid));QCOMPARE(d->m_sources.size(),2);QCOMPARE(d->m_views[1]->molecule().atoms[0].spinDensity,.8);
    QCOMPARE(original.atoms[1].displayOpacity,1.f);QCOMPARE(rotated.atoms[1].label,QString());
    const auto preview=qEnvironmentVariable("YOUNGCRAFT_PUBLICATION_PREVIEW");if(!preview.isEmpty()){QTest::qWait(180);QVERIFY(d->grab().save(preview));}d->close();
}
void SmokeTest::publicationBatchExportKeepsScale() {
    const QString rc=publicationArtifact("publication-RC.png"),ts=publicationArtifact("publication-TS.png"),session=publicationArtifact("publication-image.ycfigure");
    for(const auto &p:{rc,ts,session})QVERIFY(!QFileInfo::exists(p));auto clean=qScopeGuard([&]{for(const auto &p:{rc,ts,session})QFile::remove(p);});
    auto a=publicationFixture(),b=a;b.atoms[1].position={2.2f,0,0};MainWindow parent;auto *d=new MultiCaptureDialog({{"publication-RC",a,{},{}},{"publication-TS",b,{},{}}},&parent);d->show();QTest::qWait(150);d->m_preset->setCurrentIndex(1);QVERIFY(d->alignStructures());d->m_pixels->setValue(512);
    if(!d->m_views[0]->isValid()&&QGuiApplication::platformName()=="offscreen")QSKIP("Offscreen platform has no OpenGL context; validated on native Windows.");
    QVERIFY(d->m_views[0]->isValid());const auto images=d->renderPanels();QCOMPARE(images.size(),2);QCOMPARE(images[0].size(),images[1].size());QCOMPARE(images[0].width(),512);QVERIFY(images[0].hasAlphaChannel());QVERIFY(images[0]!=images[1]);
    QVERIFY(d->saveSession(session));d->resize(1080,780);QVERIFY(d->loadSession(session));QTest::qWait(80);const auto restored=d->renderPanels();QCOMPARE(restored,images);
    d->exportPanels(true,QFileInfo(rc).absolutePath());QVERIFY(QFileInfo::exists(rc));QVERIFY(QFileInfo::exists(ts));QCOMPARE(QImage(rc),images[0]);
    QFile protectedFile(rc);QVERIFY(protectedFile.open(QIODevice::ReadOnly));const auto bytes=protectedFile.readAll();protectedFile.close();d->exportPanels(true,QFileInfo(rc).absolutePath());QVERIFY(d->m_status->text().contains(QStringLiteral("기존 파일")));QVERIFY(protectedFile.open(QIODevice::ReadOnly));QCOMPARE(protectedFile.readAll(),bytes);
    d->m_list->item(1)->setText("publication-RC");d->exportPanels(true,QFileInfo(rc).absolutePath());QVERIFY(d->m_status->text().contains(QStringLiteral("같은 저장 이름")));d->close();
}
void SmokeTest::publicationOrbitalAndBondWorkflow() {
    auto a=publicationFixture(),b=a;CalculationData da,db;da.molecule=a;db.molecule=b;da.nbo.wiberg={{1,{"1","2","0.75"}}};db.nbo.wiberg={{1,{"1","2","1.15"}}};da.scfEnergies={-100};db.scfEnergies={-99.98};
    MainWindow parent;auto *d=new MultiCaptureDialog({{"RC",a,{},{},da},{"TS",b,{},{},db}},&parent);d->show();QTest::qWait(100);QVERIFY(d->alignStructures());d->m_views[0]->selection().atoms={0,1};d->showBondAnalysis();auto *bond=d->findChild<QTableWidget*>("PublicationBondTable");QVERIFY(bond);QCOMPARE(bond->rowCount(),1);QCOMPARE(bond->item(0,5)->text(),QString("0.400"));
    auto positive=publicationCube(a),negative=std::make_shared<CubeGrid>(*positive);for(auto &v:negative->values)v=-v;
    d->m_orbitalGrids[0].push_back({"MO10","Alpha",positive});d->m_orbitalGrids[1].push_back({"MO11","Alpha",negative});d->m_orbitalGrids[1].push_back({"MO12","Beta",positive});d->showOrbitalTracking();auto *orbitals=d->findChild<QTableWidget*>("PublicationOrbitalTable");QVERIFY(orbitals);QCOMPARE(orbitals->item(0,2)->text(),QString("MO11"));QCOMPARE(orbitals->item(0,3)->text(),QString("-1.000"));emit orbitals->cellClicked(0,0);QVERIFY(d->m_displayGrids[1]);QCOMPARE(d->m_displayGrids[1]->values,positive->values);
    d->openAnnotatedAnimation();auto *movie=d->findChild<MechanismAnimationDialog*>("MechanismAnimationDialog");QVERIFY(movie);QVERIFY(movie->m_valid);QVERIFY(movie->m_timeline.analysisCaption(0).contains("-100.000000"));QVERIFY(movie->m_timeline.analysisCaption(0).contains("0.800"));QVERIFY(movie->m_timeline.analysisCaption(1).contains(QStringLiteral("보간")));movie->seek(1);QVERIFY(movie->m_caption->text().contains("Eh"));
    if(movie->m_view->isValid()){const auto frame=movie->renderOutputFrame(1,{640,400},true,movie->m_view->cameraState());QVERIFY(!frame.isNull());}
    movie->close();d->close();
}
void SmokeTest::publicationResearchStructures() {
    QFile input("examples/Deformylation-mechanism.ycmechanism");QVERIFY(input.open(QIODevice::ReadOnly));QVector<MechanismStep> steps;MechanismOptions options;QString error;QVERIFY2(MechanismTimeline::loadProject(input.readAll(),steps,options,&error),qPrintable(error));QVERIFY(steps.size()>=3);
    QVector<CaptureSource> sources;for(int i=0;i<3;++i)sources.push_back({steps[i].name,steps[i].molecule,{},{}});MainWindow parent;auto *d=new MultiCaptureDialog(sources,&parent);d->show();QTest::qWait(150);
    // The supplied research project preserves source atom order. Explicitly confirm it.
    for(int s=0;s<3;++s){QCOMPARE(sources[s].molecule.atoms.size(),sources[0].molecule.atoms.size());for(int i=0;i<sources[s].molecule.atoms.size();++i){QCOMPARE(sources[s].molecule.atoms[i].atomicNumber,sources[0].molecule.atoms[i].atomicNumber);d->m_mappings[s][i]=i;}d->m_confirmed[s]=true;}
    QVector<int> anchors;for(int i=0;i<sources[0].molecule.atoms.size();++i)if(sources[0].molecule.atoms[i].atomicNumber==27||sources[0].molecule.atoms[i].atomicNumber==7)anchors<<i;
    QVERIFY(anchors.size()>=3);d->m_views[0]->selection().atoms=QSet<int>(anchors.cbegin(),anchors.cend());d->m_preset->setCurrentIndex(1);QVERIFY(d->alignStructures());QVERIFY(std::isfinite(d->m_fits[2].rmsd));d->m_atomLabels->setChecked(true);d->m_pixels->setValue(768);
    if(!d->m_views[0]->isValid()&&QGuiApplication::platformName()=="offscreen")QSKIP("Offscreen platform has no OpenGL context; validated on native Windows.");
    const auto images=d->renderPanels();QCOMPARE(images.size(),3);for(const auto &image:images){QVERIFY(!ImageExporter::contentBounds(image).isEmpty());QCOMPARE(image.width(),768);QCOMPARE(image.size(),images[0].size());}
    const auto preview=qEnvironmentVariable("YOUNGCRAFT_PUBLICATION_RESEARCH_PREVIEW");if(!preview.isEmpty())QVERIFY(d->grab().save(preview));d->close();
}
void SmokeTest::publicationShortcutOpensFromEmptyWindow() {
    MainWindow window;window.show();window.activateWindow();QApplication::setActiveWindow(&window);QTest::qWait(100);
    auto *action=window.findChild<QAction*>("OpenMultiCapture");QVERIFY(action);QVERIFY(action->associatedObjects().contains(&window));
    for(auto *candidate:window.findChildren<QAction*>())QVERIFY(!candidate->shortcuts().contains(QKeySequence("Ctrl+Shift+V")));
    QTest::keyClick(&window,Qt::Key_F,Qt::ControlModifier|Qt::AltModifier);
    QTRY_VERIFY(window.findChild<QDialog*>("MultiCaptureDialog"));auto *dialog=static_cast<MultiCaptureDialog*>(window.findChild<QDialog*>("MultiCaptureDialog"));QVERIFY(dialog->m_sources.isEmpty());QVERIFY(dialog->findChild<QPushButton*>("LoadFigureSession"));dialog->close();
}
