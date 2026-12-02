#pragma once

#include <QColor>
#include <QObject>
#include <QSettings>

#include "theme.h"

// The colours of the interface, in a dark and a light set. One switch
// changes the window, the panels, and the drawing together, and is
// remembered for the next start.
class Appearance : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool light READ light WRITE setLight NOTIFY changed)
    // How the side panels are arranged, as the window wrote it down.
    Q_PROPERTY(QString panels READ panels WRITE setPanels NOTIFY panelsChanged)
    Q_PROPERTY(QColor window READ window NOTIFY changed)
    Q_PROPERTY(QColor panel READ panel NOTIFY changed)
    Q_PROPERTY(QColor cell READ cell NOTIFY changed)
    Q_PROPERTY(QColor hover READ hover NOTIFY changed)
    Q_PROPERTY(QColor pressed READ pressed NOTIFY changed)
    Q_PROPERTY(QColor border READ border NOTIFY changed)
    Q_PROPERTY(QColor text READ text NOTIFY changed)
    Q_PROPERTY(QColor soft READ soft NOTIFY changed)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed)
    Q_PROPERTY(QColor faint READ faint NOTIFY changed)
    Q_PROPERTY(QColor bubble READ bubble NOTIFY changed)
    Q_PROPERTY(QColor field READ field NOTIFY changed)
    Q_PROPERTY(QColor errorBack READ errorBack NOTIFY changed)
    Q_PROPERTY(QColor errorBorder READ errorBorder NOTIFY changed)
    Q_PROPERTY(QColor errorText READ errorText NOTIFY changed)
    Q_PROPERTY(QColor accentText READ accentText NOTIFY changed)

public:
    explicit Appearance(Theme *theme, bool remember = true, QObject *parent = nullptr)
        : QObject(parent), m_theme(theme), m_remember(remember) {
        if (remember)
            m_light = QSettings().value("appearance/light", false).toBool();
        if (theme)
            connect(theme, &Theme::changed, this, &Appearance::changed);
    }

    QString panels() const { return m_remember ? QSettings().value("window/panels").toString() : m_panels; }
    void setPanels(const QString &panels) {
        if (panels == this->panels())
            return;
        m_panels = panels;
        if (m_remember)
            QSettings().setValue("window/panels", panels);
        emit panelsChanged();
    }

    bool light() const { return m_light; }
    void setLight(bool light) {
        if (light == m_light)
            return;
        m_light = light;
        if (m_remember)
            QSettings().setValue("appearance/light", light);
        emit changed();
    }

    QColor window() const { return pick("#0e0e10", "#f1f1f4"); }
    QColor panel() const { return pick("#141417", "#fafafb"); }
    QColor cell() const { return pick("#1a1a1e", "#ececf0"); }
    QColor hover() const { return pick("#222228", "#e2e2e8"); }
    QColor pressed() const { return pick("#2c2c33", "#d6d6de"); }
    QColor border() const { return pick("#26262c", "#d9d9e0"); }
    QColor text() const { return pick("#ededf2", "#16171a"); }
    QColor soft() const { return pick("#d9d9e0", "#2a2c33"); }
    QColor muted() const { return pick("#8d8e99", "#62646e"); }
    QColor faint() const { return pick("#6d6e78", "#8a8c96"); }
    QColor bubble() const { return pick("#1c1c21", "#ffffff"); }
    QColor field() const { return pick("#1e1e24", "#ffffff"); }
    QColor errorBack() const { return pick("#2a1a1c", "#fdecec"); }
    QColor errorBorder() const { return pick("#5a2a2e", "#f0b8b8"); }
    QColor errorText() const { return pick("#ffb0b0", "#a32020"); }
    // The accent as a text colour: on a light window a bright accent is
    // darkened until it can be read.
    QColor accentText() const {
        QColor accent(m_theme ? m_theme->accent() : QString("#FFD60A"));
        if (!m_light)
            return accent;
        while (accent.lightnessF() > 0.32)
            accent = accent.darker(115);
        return accent;
    }

signals:
    void changed();
    void panelsChanged();

private:
    QColor pick(const char *dark, const char *light) const { return QColor(m_light ? light : dark); }

    Theme *m_theme;
    bool m_remember;
    bool m_light = false;
    QString m_panels;
};
