#include "updater.h"
#include "i18n.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QVersionNumber>

static const char *kRepo = "elkarbeenus/Lakuen-System-Monitor";
static const char *kOld = ".previous";

Updater::Updater(QObject *parent) : QObject(parent) {}

QString Updater::releasesUrl() { return QString("https://github.com/%1/releases/latest").arg(kRepo); }
QString Updater::appImage()
{
    const QString p = qEnvironmentVariable("APPIMAGE");
    // APPIMAGE is inherited by child processes, so make sure it is really ours
    const QString dir = qEnvironmentVariable("APPDIR");
    return !p.isEmpty() && !dir.isEmpty() && QCoreApplication::applicationDirPath().startsWith(dir) && QFile::exists(p) ? p : QString();
}
bool Updater::canInstall()
{
    const QString p = appImage();
    return !p.isEmpty() && QFileInfo(p).isWritable() && QFileInfo(QFileInfo(p).path()).isWritable();
}
bool Updater::isNewer(const QString &tag, const QString &current)
{
    auto v = [](QString s) { if (s.startsWith('v')) s.remove(0, 1); return QVersionNumber::fromString(s).normalized(); };
    return !v(tag).isNull() && v(tag) > v(current);
}
QString Updater::shaFor(const QByteArray &sum)
{
    static const QRegularExpression re("^([0-9a-fA-F]{64})(\\s|$)");
    const auto m = re.match(QString::fromLatin1(sum));
    return m.hasMatch() ? m.captured(1).toLower() : QString();
}
void Updater::cleanUp() { const QString p = appImage(); if (!p.isEmpty()) QFile::remove(p + kOld); }

void Updater::set(State s, const QString &msg) { m_state = s; m_msg = msg; emit changed(); }

QNetworkReply *Updater::get(const QUrl &u)
{
    QNetworkRequest r(u);
    r.setHeader(QNetworkRequest::UserAgentHeader, "Lakuen-System-Monitor");
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(30000);
    return m_net.get(r);
}

void Updater::check(bool install)
{
    if (m_state == Checking || m_state == Downloading || m_state == Ready) return;
    m_install = install;
    set(Checking, L("Looking for updates …", "Suche nach Updates …"));
    auto *r = get(QUrl(QString("https://api.github.com/repos/%1/releases/latest").arg(kRepo)));
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) return set(Failed, L("Update check failed: %1", "Update-Prüfung fehlgeschlagen: %1").arg(r->errorString()));
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        const QString tag = o["tag_name"].toString();
        if (tag.isEmpty()) return set(Failed, L("GitHub sent an unexpected answer.", "GitHub hat unerwartet geantwortet."));
        if (!isNewer(tag, QCoreApplication::applicationVersion()))
            return set(UpToDate, L("You have the latest version (%1).", "Du hast die neueste Version (%1).").arg(QCoreApplication::applicationVersion()));
        m_version = tag.mid(tag.startsWith('v') ? 1 : 0);
        m_notes = o["body"].toString();
        m_url.clear(); m_sumUrl.clear();
        for (const auto &a : o["assets"].toArray()) {
            const QString n = a.toObject()["name"].toString();
            const QUrl u(a.toObject()["browser_download_url"].toString());
            if (u.scheme() != "https") continue;
            if (n.endsWith("x86_64.AppImage")) { m_url = u; m_size = qint64(a.toObject()["size"].toDouble()); }
            else if (n.endsWith("x86_64.AppImage.sha256")) m_sumUrl = u;
        }
        if (m_url.isEmpty() || m_sumUrl.isEmpty()) return set(Failed, L("Version %1 has no download yet.", "Version %1 hat noch keinen Download.").arg(m_version));
        set(Available, L("Version %1 is available.", "Version %1 ist verfügbar.").arg(m_version));
        if (m_install && canInstall()) download();
    });
}

void Updater::download()
{
    if (m_state != Available) return;
    if (!canInstall()) return set(Failed, L("This copy cannot update itself. Please download it from GitHub.", "Diese Kopie kann sich nicht selbst aktualisieren. Bitte von GitHub laden."));
    set(Downloading, L("Downloading version %1 …", "Lade Version %1 …").arg(m_version));
    fetchSum();
}
void Updater::fetchSum()
{
    auto *r = get(m_sumUrl);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        m_sha = r->error() == QNetworkReply::NoError ? shaFor(r->readAll()) : QString();
        if (m_sha.isEmpty()) return set(Failed, L("The checksum could not be loaded.", "Die Prüfsumme konnte nicht geladen werden."));
        fetchFile();
    });
}
void Updater::fetchFile()
{
    m_file.setFileName(appImage() + ".part");
    m_hash.reset();
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return set(Failed, m_file.errorString());
    auto *r = get(m_url);
    connect(r, &QNetworkReply::downloadProgress, this, &Updater::progress);
    connect(r, &QNetworkReply::readyRead, this, [this, r] {
        const QByteArray d = r->readAll();
        m_hash.addData(d);
        if (m_file.write(d) != d.size()) r->abort();     // e.g. disk full
    });
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        const bool good = r->error() == QNetworkReply::NoError && m_file.flush();
        m_file.close();
        if (!good) { m_file.remove(); return set(Failed, L("Download failed: %1", "Download fehlgeschlagen: %1").arg(r->errorString())); }
        finish();
    });
}
void Updater::finish()
{
    const QString cur = appImage(), part = m_file.fileName();
    QFile f(part);
    const bool elf = f.open(QIODevice::ReadOnly) && f.read(4) == QByteArray("\x7f" "ELF");
    f.close();
    if (!elf || f.size() != m_size || QString::fromLatin1(m_hash.result().toHex()) != m_sha) {
        f.remove();
        return set(Failed, L("The download was damaged and has been discarded. Nothing was changed.", "Der Download war beschädigt und wurde verworfen. Es wurde nichts geändert."));
    }
    f.setPermissions(QFile::permissions(cur) | QFile::ExeOwner | QFile::ExeUser);
    QFile::remove(cur + kOld);
    if (!QFile::rename(cur, cur + kOld)) { f.remove(); return set(Failed, L("The file could not be replaced.", "Die Datei konnte nicht ersetzt werden.")); }
    if (!QFile::rename(part, cur)) {
        QFile::rename(cur + kOld, cur);                  // put the working version back
        return set(Failed, L("The file could not be replaced.", "Die Datei konnte nicht ersetzt werden."));
    }
    set(Ready, L("Version %1 is installed and starts next time.", "Version %1 ist installiert und startet beim nächsten Mal.").arg(m_version));
}
