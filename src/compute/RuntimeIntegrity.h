#pragma once
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace youngcraft {
// The single-file launcher binds the running application to its embedded manifest.
// Heavy calculation runtimes are checked just before their first use, not at startup.
inline QString verifyBundledRuntime(const QString &directory, const QString &packageRoot = QCoreApplication::applicationDirPath()) {
    const auto expected = qgetenv("YOUNGCRAFT_MANIFEST_SHA256").toLower();
    if (expected.isEmpty()) return {};
    const QDir root(packageRoot);
    QFile manifest(root.filePath(QStringLiteral("package-manifest.json")));
    if (!manifest.open(QIODevice::ReadOnly)) return QStringLiteral("실행 패키지 검증 목록을 읽지 못했습니다.");
    const auto bytes = manifest.readAll();
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != expected)
        return QStringLiteral("실행 패키지 검증 목록이 일치하지 않습니다.");
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || document.object().value("schema").toInt() != 1)
        return QStringLiteral("실행 패키지 검증 목록 형식 오류");
    const QString prefix = directory + '/';
    QSet<QString> known;
    for (const auto &value : document.object().value("files").toArray()) {
        const auto record = value.toObject();
        const auto relative = record.value("path").toString().replace('\\', '/');
        if (!relative.startsWith(prefix, Qt::CaseInsensitive)) continue;
        const auto parts = relative.split('/');
        if (parts.contains("..") || parts.contains(".") || parts.contains("") || QDir::isAbsolutePath(relative) || relative.contains(':'))
            return QStringLiteral("실행 패키지 경로 오류: %1").arg(relative);
        const auto path = root.filePath(relative);
        QString ancestor = path;
        while (ancestor.size() >= root.absolutePath().size()) {
            if (QFileInfo(ancestor).isSymLink()) return QStringLiteral("실행 패키지 연결 경로 오류: %1").arg(relative);
            const auto parent = QFileInfo(ancestor).absolutePath();
            if (parent == ancestor) break;
            ancestor = parent;
        }
        QFile file(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || file.size() != qint64(record.value("size").toDouble()) || !hash.addData(&file) ||
            hash.result().toHex() != record.value("sha256").toString().toLatin1().toLower())
            return QStringLiteral("실행 패키지 SHA256 불일치: %1").arg(relative);
        known.insert(relative.toLower());
    }
    if (known.isEmpty()) return QStringLiteral("실행 패키지에 %1 검증 정보가 없습니다.").arg(directory);
    QDirIterator files(root.filePath(directory), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto path = files.next();
        const auto suffix = QFileInfo(path).suffix().toLower();
        if ((suffix == "exe" || suffix == "dll") && !known.contains(root.relativeFilePath(path).replace('\\', '/').toLower()))
            return QStringLiteral("목록에 없는 실행 파일: %1").arg(path);
    }
    return {};
}
}
