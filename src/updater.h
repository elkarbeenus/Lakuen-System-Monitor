#pragma once
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>

class QNetworkReply;

// Updates the AppImage in place from the GitHub releases of this project.
// Order: ask GitHub -> download next to the running file -> check SHA-256 and file type -> swap.
class Updater : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed };
    explicit Updater(QObject *parent = nullptr);
    void check(bool install);                            // install: download right away when newer
    void download();
    State state() const { return m_state; }
    QString message() const { return m_msg; }
    QString newVersion() const { return m_version; }
    static QString appImage();                           // path of the running AppImage, empty when not one
    static bool canInstall();
    static bool isNewer(const QString &tag, const QString &current);
    static QString tagFrom(const QString &path);         // ".../releases/tag/v1.2.3" -> "v1.2.3"
    static QString shaFor(const QByteArray &sumFile);
    static QString releasesUrl();
    static void cleanUp();                               // removes the previous version after a good start
signals:
    void changed();
    void progress(qint64 done, qint64 total);
private:
    void set(State s, const QString &msg);
    QNetworkReply *get(const QUrl &u);
    void fetchSum();
    void fetchFile();
    void finish();
    QNetworkAccessManager m_net;
    State m_state = Idle;
    QString m_msg, m_version, m_sha;
    QUrl m_url, m_sumUrl;
    bool m_install = false;
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};
