#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QUrl>
#include <QVariantList>

#include "model.h"

// The open diagram and everything that can happen to it. QML and the canvas
// only ever change the diagram through here, so every change is undoable and
// marks the file as unsaved.
class Document : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString filePath READ filePath NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool empty READ empty NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QStringList selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)

public:
    explicit Document(QObject *parent = nullptr);

    const Diagram &diagram() const { return m_diagram; }
    QString title() const;
    QString filePath() const { return m_path; }
    bool dirty() const { return m_dirty; }
    bool empty() const { return m_diagram.nodes.isEmpty(); }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int revision() const { return m_revision; }
    QStringList selection() const { return m_selection; }
    QVariantMap selected() const;
    QVariantMap stats() const;
    QString message() const { return m_message; }
    // The saved states of this file that were kept, newest first.
    QVariantList versions() const;
    // Puts an earlier version on the canvas as one undoable step; the file
    // itself changes only with the next save.
    Q_INVOKABLE bool restoreVersion(const QString &id);
    Q_INVOKABLE void refreshVersions() { emit versionsChanged(); }

    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool openUrl(const QUrl &url);
    Q_INVOKABLE void newDiagram();
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QString &path);
    Q_INVOKABLE bool exportTo(const QString &path, bool dark);
    Q_INVOKABLE QString suggestedName(const QString &suffix) const;
    Q_INVOKABLE QString folder() const;
    Q_INVOKABLE bool needsNativeFormat() const { return m_diagram.hasNonBpmn(); }

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE QString addNode(const QString &type, double x, double y);
    Q_INVOKABLE QString appendNode(const QString &sourceId, const QString &type);
    Q_INVOKABLE QString connectNodes(const QString &sourceId, const QString &targetId);
    Q_INVOKABLE void rename(const QString &id, const QString &name);
    Q_INVOKABLE void setType(const QString &id, const QString &type);
    Q_INVOKABLE void setProp(const QString &id, const QString &key, const QVariant &value);
    Q_INVOKABLE void setDiagramName(const QString &name);
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection() { setSelection({}); }
    Q_INVOKABLE void select(const QString &id) { setSelection({id}); }
    Q_INVOKABLE void copy();
    Q_INVOKABLE void paste(double x, double y);
    Q_INVOKABLE void autoLayout();
    Q_INVOKABLE void resetRoute(const QString &edgeId);
    Q_INVOKABLE void rerouteFlows();
    Q_INVOKABLE QString nameOf(const QString &id) const;
    Q_INVOKABLE QVariantList palette(const QString &notation) const;
    Q_INVOKABLE QVariantList typeChoices(const QString &type) const;
    Q_INVOKABLE QVariantList issues() const;
    Q_INVOKABLE void say(const QString &message);

    // For the assistant: applies operations as one undo step.
    int applyOps(const QJsonArray &ops, QStringList *errors);

    // For the canvas.
    void setSelection(const QStringList &ids);
    void beginMove();
    void moveBy(const QPointF &delta);
    void endMove();
    void beginEdgeEnd(const QString &edgeId, bool sourceEnd);
    void dragEdgeEnd(const QPointF &point, const QString &over, double snap);
    void endEdgeEnd();
    void beginResize(const QString &id);
    void resizeTo(const QRectF &rect);

signals:
    void changed();
    void selectionChanged();
    void selectedChanged();
    void messageChanged();
    void versionsChanged();
    void loaded();

private:
    void push();
    void touch();
    void restore(const Diagram &diagram);
    void reparent(const QStringList &ids);
    QString addLane(const QPointF &at);

    Diagram m_diagram;
    QString m_path;
    bool m_dirty = false;
    int m_revision = 0;
    QStringList m_selection;
    QString m_message;
    QVector<Diagram> m_undo, m_redo;

    QHash<QString, QRectF> m_startRects;
    QHash<QString, QVector<QPointF>> m_startPoints;
    QStringList m_moveRoots;
    bool m_moved = false;
    QString m_endEdge;
    bool m_endSource = false;
    QString m_resizeId;
    QRectF m_resizeStart;

    QVector<Node> m_clipNodes;
    QVector<Edge> m_clipEdges;
};
