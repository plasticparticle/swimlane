#pragma once

#include <QColor>
#include <QImage>
#include <QQuickPaintedItem>

#include "document.h"

// The drawing surface: paints the diagram as vectors at any zoom, and turns
// mouse and wheel input into panning, selecting, moving, resizing, and
// connecting.
class Canvas : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Document *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(bool connecting READ connecting NOTIFY connectingChanged)
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY overlayChanged)
    Q_PROPERTY(QVariantMap hoverDetails READ hoverDetails NOTIFY hoverChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QRectF visibleScene READ visibleScene NOTIFY viewChanged)
    Q_PROPERTY(bool cropped READ cropped NOTIFY viewChanged)
    Q_PROPERTY(QStringList hits READ hits NOTIFY hitsChanged)

public:
    explicit Canvas(QQuickItem *parent = nullptr);

    Document *document() const { return m_doc; }
    void setDocument(Document *document);
    double zoom() const { return m_zoom; }
    bool dark() const { return m_dark; }
    void setDark(bool dark);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent);
    bool connecting() const { return !m_connectFrom.isEmpty(); }
    QRectF selectionRect() const;
    // The notes and data of the element under the pointer, with where to
    // show them; empty when it has none.
    QVariantMap hoverDetails() const;

    // What is being searched for. While it is not empty, the hits are
    // highlighted and everything else is drawn faint.
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QStringList hits() const;

    void paint(QPainter *painter) override;

    Q_INVOKABLE void fit();
    Q_INVOKABLE void zoomBy(double factor);
    Q_INVOKABLE void zoomAt(double factor, double x, double y);
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE void startConnect();
    Q_INVOKABLE void cancel();
    // Where something new should land: under the pointer when it is over the
    // drawing, in the middle of the view otherwise.
    Q_INVOKABLE QPointF insertPoint() const;
    Q_INVOKABLE QPointF toScene(double x, double y) const;
    Q_INVOKABLE QRectF itemRect(const QString &id) const;
    Q_INVOKABLE void reveal(const QString &id);
    // The part of the drawing the window shows, and whether some of the
    // diagram lies outside it.
    QRectF visibleScene() const { return QRectF(scene(QPointF(0, 0)), scene(QPointF(width(), height()))); }
    bool cropped() const;
    Q_INVOKABLE void centerOn(double x, double y);

signals:
    void documentChanged();
    void viewChanged();
    void darkChanged();
    void accentChanged();
    void connectingChanged();
    void overlayChanged();
    void hoverChanged();
    void searchChanged();
    void hitsChanged();
    void editRequested(const QString &id);
    void linkRequested(const QString &link);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    enum class Mode { Idle, Pan, Move, Resize, Lasso, EdgeEnd, Segment, Lane };

    QPointF scene(const QPointF &item) const { return (item - m_offset) / m_zoom; }
    QString nodeAt(const QPointF &scenePoint, bool wholePools) const;
    QString edgeAt(const QPointF &scenePoint) const;
    QString hit(const QPointF &scenePoint) const;
    int handleAt(const QPointF &scenePoint) const;
    int edgeEndAt(const QPointF &scenePoint) const;
    int segmentAt(const QPointF &scenePoint) const;
    const Node *selectedLane() const;
    bool laneHandleAt(const QPointF &scenePoint) const;
    const Edge *selectedEdge() const;
    const QHash<QString, QRectF> &labels() const;
    const Node *resizable() const;
    void refresh();

    Document *m_doc = nullptr;
    double m_zoom = 1;
    QPointF m_offset;
    bool m_dark = true;
    QColor m_accent{"#FFD60A"};
    bool m_fitPending = false, m_openAtStart = false;
    int m_fitMode = 0;
    mutable QHash<QString, QRectF> m_labels;
    mutable int m_labelRevision = -1;

    Mode m_mode = Mode::Idle;
    QPointF m_pressItem, m_pressScene, m_pressOffset, m_cursor;
    bool m_hovered = false, m_dragged = false;
    int m_handle = -1;
    QRectF m_resizeStart;
    QString m_hover, m_connectFrom, m_pressHit;
    // The decision whose rule count is under the pointer: its rules show.
    QString m_peek;
    QString tableMarkAt(const QPointF &scenePoint) const;
    bool m_toggle = false;
    QHash<int, QPair<double, QPointF>> m_views;
    QString m_search;
    mutable QStringList m_hits;
    mutable int m_hitRevision = -1;
};

// The whole diagram small, with a frame around what the window shows.
// Clicking or dragging in it moves the view there.
class MiniMap : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Document *document READ document WRITE setDocument NOTIFY changed)
    Q_PROPERTY(QRectF view READ view WRITE setView NOTIFY changed)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY changed)

public:
    explicit MiniMap(QQuickItem *parent = nullptr);
    Document *document() const { return m_doc; }
    void setDocument(Document *document);
    QRectF view() const { return m_view; }
    void setView(const QRectF &view) { m_view = view; update(); }
    bool dark() const { return m_dark; }
    void setDark(bool dark) { m_dark = dark; m_revision = -1; update(); }
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent) { m_accent = accent; m_revision = -1; update(); }
    void paint(QPainter *painter) override;

signals:
    void changed();
    void moved(double x, double y);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    void go(const QPointF &at);
    Document *m_doc = nullptr;
    QRectF m_view, m_shown;
    double m_scale = 1;
    QPointF m_origin;
    bool m_dark = true;
    QColor m_accent{"#FFD60A"};
    QImage m_picture;
    int m_revision = -1;
};

// One element drawn small, for the palette.
class ShapeIcon : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString type READ type WRITE setType NOTIFY typeChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY accentChanged)

public:
    bool dark() const { return m_dark; }
    void setDark(bool dark) { m_dark = dark; emit accentChanged(); update(); }
    explicit ShapeIcon(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); }
    QString type() const { return m_type; }
    void setType(const QString &type) { m_type = type; emit typeChanged(); update(); }
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent) { m_accent = accent; emit accentChanged(); update(); }
    void paint(QPainter *painter) override;

signals:
    void typeChanged();
    void accentChanged();

private:
    QString m_type;
    QColor m_accent{"#FFD60A"};
    bool m_dark = true;
};
