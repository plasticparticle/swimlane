#pragma once

#include <QObject>
#include <QVariantMap>

// Open and save dialogs through xdg-desktop-portal, so they are the
// desktop's own dialogs. The pattern follows Omacut (MIT, David Heinemeier
// Hansson).
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr);

    Q_INVOKABLE void pickOpen(const QString &title);
    Q_INVOKABLE void pickFolder(const QString &title);
    Q_INVOKABLE void pickFiles(const QString &title);
    Q_INVOKABLE void pickSave(const QString &title, const QString &name, const QString &folder, const QString &purpose);

signals:
    void openPicked(const QString &path);
    void folderPicked(const QString &path);
    void filesPicked(const QStringList &paths);
    void savePicked(const QString &path, const QString &purpose);
    void failed(const QString &message);

private slots:
    void response(uint code, const QVariantMap &results);

private:
    void call(const QString &method, const QString &title, QVariantMap options);

    QString m_request, m_purpose;
    enum class Kind { Open, Save, Folder, Files } m_kind = Kind::Open;
};
