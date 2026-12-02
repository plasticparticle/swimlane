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
    Q_PROPERTY(bool decisionModel READ decisionModel NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QStringList selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(QVariantList colors READ colors NOTIFY changed)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int currentTab READ currentTab NOTIFY tabsChanged)
    Q_PROPERTY(bool anyDirty READ anyDirty NOTIFY tabsChanged)
    Q_PROPERTY(QStringList knownLabels READ knownLabels NOTIFY changed)

public:
    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    // Unsaved diagrams are written to a recovery folder every few seconds.
    // A normal exit clears them; after a crash the next start finds them.
    Q_INVOKABLE void keepRecovery();
    // What an earlier Swimlane left behind: {id, title, path, when}.
    Q_INVOKABLE QVariantList recoverable() const;
    Q_INVOKABLE bool recover(const QString &id);
    Q_INVOKABLE void discardRecovery(const QString &id);

    const Diagram &diagram() const { return m_diagram; }
    QString title() const;
    QString filePath() const { return m_path; }
    bool dirty() const { return m_dirty; }
    bool empty() const { return m_diagram.nodes.isEmpty(); }
    bool decisionModel() const;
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
    // Called when a project is opened or closed around the open diagram.
    void projectChanged();
    // A file of the project got another name: the tabs showing it follow.
    void fileRenamed(const QString &from, const QString &to);

    // Several diagrams can be open at once, one of them in front. The
    // others keep their state, undo history included.
    QVariantList tabs() const;
    int currentTab() const { return m_current; }
    int currentTabId() const { return m_tabs.value(m_current).id; }
    bool anyDirty() const;
    Q_INVOKABLE int firstDirtyTab() const;
    // Opens the file beside what is open; a file that is open already
    // comes to the front instead.
    Q_INVOKABLE bool openInTab(const QString &path);
    Q_INVOKABLE void newTab();
    Q_INVOKABLE void switchTab(int index);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void forgetChanges();

    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool openUrl(const QUrl &url);
    Q_INVOKABLE void newDiagram();
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QString &path);
    Q_INVOKABLE bool exportTo(const QString &path, bool dark);
    bool exportPicture(const QString &path, bool dark);
    Q_INVOKABLE QString suggestedName(const QString &suffix) const;
    Q_INVOKABLE QString folder() const;
    Q_INVOKABLE bool needsNativeFormat() const { return m_diagram.hasNonBpmn(); }
    // The file type that can hold this diagram: bpmn, dmn, or swim.
    Q_INVOKABLE QString saveSuffix() const;
    // The notation most of the diagram is drawn in, for the palette.
    Q_INVOKABLE QString notation() const;
    // False when the open file's type cannot hold what the diagram now has.
    Q_INVOKABLE bool canSaveInPlace() const;

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE QString addNode(const QString &type, double x, double y);
    Q_INVOKABLE QString appendNode(const QString &sourceId, const QString &type);
    Q_INVOKABLE QString connectNodes(const QString &sourceId, const QString &targetId);
    Q_INVOKABLE void rename(const QString &id, const QString &name);
    Q_INVOKABLE void setType(const QString &id, const QString &type);
    Q_INVOKABLE void setProp(const QString &id, const QString &key, const QVariant &value);
    Q_INVOKABLE void setDiagramName(const QString &name);
    // The decision table of a DMN decision: {hitPolicy, inputs, outputs, rules}.
    Q_INVOKABLE void setTable(const QString &id, const QVariantMap &table);
    // Unfolds a decision's table inside its shape, or folds it away again.
    Q_INVOKABLE void showTable(const QString &id, bool shown);

    // The palette of this diagram: {id, name, color}. Elements point at a
    // colour by id, so renaming or re-tinting one changes all that use it.
    QVariantList colors() const { return m_diagram.colors(); }
    Q_INVOKABLE QString addColor(const QString &name, const QString &color);
    Q_INVOKABLE void changeColor(const QString &id, const QString &name, const QString &color);
    // Elements that used the colour go back to the usual one.
    Q_INVOKABLE void removeColor(const QString &id);
    Q_INVOKABLE int colorUse(const QString &id) const;
    // Colours everything that is selected; an empty id takes the colour off.
    Q_INVOKABLE void colorSelection(const QString &colorId);
    Q_INVOKABLE void addLabel(const QString &id, const QString &label);
    Q_INVOKABLE void removeLabel(const QString &id, const QString &label);
    // Every label used in this diagram, for suggestions.
    QStringList knownLabels() const;
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection() { setSelection({}); }
    Q_INVOKABLE void select(const QString &id) { setSelection({id}); }
    Q_INVOKABLE void copy();
    Q_INVOKABLE void paste(double x, double y);
    Q_INVOKABLE void autoLayout();
    Q_INVOKABLE void groupDecisions();
    Q_INVOKABLE void resetRoute(const QString &edgeId);
    // Opens a sub-process up to show its steps, or closes it again.
    Q_INVOKABLE void setCollapsed(const QString &id, bool collapsed);
    // Lines the selected shapes up: left, right, top, bottom, center (on one
    // upright line), middle (on one level line), or spreads them evenly
    // (spreadH, spreadV).
    Q_INVOKABLE void align(const QString &how);
    // Swaps a lane with the one before (-1) or after (+1) it in its pool.
    Q_INVOKABLE void moveLane(const QString &id, int step);
    // Which rules of a decision table apply to the given input values:
    // {matches: [row…], outputs: [[…]…], unclear: [row…]}.
    Q_INVOKABLE QVariantMap tryTable(const QVariantMap &table, const QStringList &inputs) const;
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
    // Moves one stretch of a flow sideways; the flow then keeps the path
    // it was given until it is handed back to automatic routing.
    void beginSegment(const QString &edgeId, int index);
    void dragSegment(const QPointF &point, bool snap);
    void endSegment();
    // Makes one lane taller or lower from its lower edge.
    void resizeLane(const QString &id, double height);
    void beginResize(const QString &id);
    void resizeTo(const QRectF &rect);

signals:
    void changed();
    void selectionChanged();
    void selectedChanged();
    void messageChanged();
    void versionsChanged();
    void tabsChanged();
    void aboutToSwitch(int tabId);
    void switched(int tabId);
    void tabClosed(int tabId);
    void loaded();

private:
    struct Tab {
        int id = 0;
        Diagram diagram;
        QString path;
        bool dirty = false;
        QVector<Diagram> undo, redo;
        QStringList selection;
    };
    void fitDecision(Node &node);
    void park();
    void unpark(int index);
    static QString titleOf(const Diagram &diagram, const QString &path);
    QVector<Tab> m_tabs;
    int m_current = 0, m_nextTab = 1;

    void push();
    void sharePalette();
    void followPalette();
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
    QString m_segEdge;
    int m_segIndex = -1;
    QVector<QPointF> m_segStart;
    QString m_resizeId;
    QRectF m_resizeStart;

    QVector<Node> m_clipNodes;
    QVector<Edge> m_clipEdges;
};
