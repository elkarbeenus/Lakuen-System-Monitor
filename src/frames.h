#pragma once
#include "types.h"
#include <QFile>

// Frame rate of the running game, read from the log the game or MangoHud writes. Nothing is injected.
class FrameReader {
public:
    explicit FrameReader(const QString &mangoFolder = folder()) : m_folder(mangoFolder) {}
    static QString folder();                              // where the launch option lets MangoHud write
    static QString launchOption();
    Frames poll(qint64 nowMs);
    // Parsers, public for the tests
    struct Mango { int time = -1, columns = 0; bool header(const QByteArray &line); double frametime(const QByteArray &line) const; };
    struct Peng { qint64 t = 0, frame = 0; bool menu = false; double fps = NaN; qint64 at = 0; void line(QByteArray l); };
private:
    void look(qint64 now);
    void open(const QString &path, bool mango);
    void close() { m_f.close(); m_part.clear(); m_out = {}; m_seen = 0; }
    QString m_folder;
    QFile m_f; bool m_isMango = false; QByteArray m_part;
    Mango m_mango; Peng m_peng;
    Frames m_out; qint64 m_seen = 0, m_looked = 0;
};
